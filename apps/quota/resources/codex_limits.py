"""Standalone Codex device client. No browser cookies or desktop login files."""
import base64
import contextlib
from calendar import monthrange
from datetime import datetime, timedelta, timezone
import json
import os
import re
import socket
import ssl
import stat
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

# Public OAuth client identifier and protocol used by the open-source Codex client.
# See codex-rs/login/src/{device_code_auth.rs,auth/manager.rs} in openai/codex.
CLIENT_ID = "app_EMoamEEZ73f0CkXaXp7hrann"
AUTH = "https://auth.openai.com"
DEVICE = AUTH + "/api/accounts/deviceauth/"
TOKEN = AUTH + "/oauth/token"
USAGE = "https://chatgpt.com/backend-api/wham/usage"
MAX_SESSION = 65536
# Only pass known, short tier names to the display. Never echo arbitrary fields.
PLAN_NAMES = {
    "free": "Free", "go": "Go", "plus": "Plus", "pro": "Pro", "prolite": "Pro Lite",
    "promax": "Pro Max", "team": "Team", "business": "Business", "enterprise": "Enterprise",
    "edu": "Edu", "edu_plus": "Edu Plus", "edu_pro": "Edu Pro", "sci": "Sci", "sci_plus": "Sci Plus",
}


class QueryError(Exception):
    """Only fixed, non-sensitive status names may cross the UI boundary."""


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def connection_error(error, url):
    if isinstance(error, ssl.SSLCertVerificationError):
        code = getattr(error, "verify_code", None)
        if code in (9, 10):
            return "clock"
        if code in (2, 18, 19, 20, 21, 27):
            return "ca"
        if code == 62:
            return "hostname"
    if isinstance(error, ssl.SSLError):
        return "tls"
    if url == USAGE:
        return "usage_network"
    return "timeout" if isinstance(error, TimeoutError) else "offline"


def connectivity(url):
    """Check the two fixed services without a session, redirects or response bodies."""
    req = urllib.request.Request(url, headers={"User-Agent": "EScreen-Quota/0.1"})
    try:
        with urllib.request.build_opener(NoRedirect()).open(req, timeout=5) as response:
            return response.status
    except urllib.error.HTTPError as error:
        error.close()
        return error.code
    except OSError as error:
        reason = getattr(error, "reason", error)
        if isinstance(reason, ssl.SSLError):
            return -1
        if isinstance(reason, TimeoutError):
            return -2
        if isinstance(reason, socket.gaierror):
            return -3
        return 0


def request(url, body=None, *, form=False, headers=None):
    # Never follow a redirect with an authorization header or a token grant.
    req = urllib.request.Request(url, headers={"User-Agent": "EScreen-Quota/0.1", "Accept": "application/json",
                                               **(headers or {})})
    if body is not None:
        if form:
            req.data = urllib.parse.urlencode(body).encode()
            req.add_header("Content-Type", "application/x-www-form-urlencoded")
        else:
            req.data = json.dumps(body).encode()
            req.add_header("Content-Type", "application/json")
    try:
        # The standard HTTPS handler owns TLS verification and system trust.
        with urllib.request.build_opener(NoRedirect()).open(req, timeout=10) as response:
            if url == AUTH + "/oauth/revoke":
                return response.status, {}
            raw = response.read(256 * 1024 + 1)
            if len(raw) > 256 * 1024:
                raise QueryError("invalid")
            data = json.loads(raw)
            if not isinstance(data, dict):
                raise QueryError("invalid")
            return response.status, data
    except urllib.error.HTTPError as error:
        error.close()
        return error.code, {}
    except urllib.error.URLError as error:
        raise QueryError(connection_error(error.reason, url)) from None
    except OSError as error:
        raise QueryError(connection_error(error, url)) from None


def check(status):
    if status == 429:
        raise QueryError("busy")
    if status == 403:
        raise QueryError("denied")
    if status != 200:
        raise QueryError("offline")


def windows(payload):
    """Read only Codex's main bucket, not credits or other model allowances."""
    bucket = payload.get("rate_limit") or {}
    rows = []
    for name in ("primary_window", "secondary_window"):
        row = bucket.get(name)
        if row is None:
            continue
        used = row.get("used_percent")
        seconds = row.get("limit_window_seconds")
        reset = row.get("reset_at")
        if type(used) is not int or not 0 <= used <= 100:
            raise QueryError("invalid")
        if seconds is not None and (type(seconds) is not int or not 0 < seconds <= 31536000):
            raise QueryError("invalid")
        if reset is not None and (type(reset) is not int or not 0 < reset <= 253402300799):
            raise QueryError("invalid")
        rows.append({"left": 100 - used, "minutes": ((seconds or 0) + 59) // 60, "reset": reset or 0})
    if not rows:
        raise QueryError("empty")
    return rows


def usage_summary(payload):
    value = payload.get("plan_type")
    plan = PLAN_NAMES.get(value.strip().lower()) if isinstance(value, str) else None
    summary = {"plan": plan} if plan else {}
    try:
        summary["windows"] = windows(payload)
    except QueryError as error:
        if str(error) != "empty":
            raise
        summary["error"] = "empty"
    return summary


def validate(session):
    for field in ("access_token", "refresh_token"):
        if not re.fullmatch(r"[!-~]{1,24000}", session.get(field, "")):
            raise QueryError("invalid")
    if not re.fullmatch(r"[A-Za-z0-9_-]{0,160}", session.get("account", "")):
        raise QueryError("invalid")
    return session


def exchange(params, previous=None):
    status, data = request(TOKEN, {"client_id": CLIENT_ID, **params}, form=previous is None)
    if status in (400, 401):
        raise QueryError("login" if previous else "expired")
    check(status)
    # The account hint is only for workspace routing, never for authentication.
    # Only read it from the HTTPS exchange, never from a QR or arbitrary URL.
    account = (previous or {}).get("account", "")
    if data.get("id_token"):
        part = data["id_token"].split(".")[1]
        claims = json.loads(base64.urlsafe_b64decode(part + "=" * (-len(part) % 4)))
        account = claims.get("https://api.openai.com/auth", {}).get("chatgpt_account_id") or account
    if previous and previous.get("account") and previous["account"] != account:
        raise QueryError("login")
    return validate({"access_token": data["access_token"], "account": account,
                     "refresh_token": data.get("refresh_token") or (previous or {}).get("refresh_token")})


def pair(notify):
    status, data = request(DEVICE + "usercode", {"client_id": CLIENT_ID})
    if status == 404:
        raise QueryError("denied")
    check(status)
    code = data.get("user_code") or data.get("usercode")
    if not re.fullmatch(r"[A-Z0-9-]{4,16}", code) or not data.get("device_auth_id"):
        raise QueryError("invalid")
    interval = max(3, int(data.get("interval") or 5))
    lifetime = min(900, int(data.get("expires_in") or 900))
    if data.get("expires_at"):
        expires = datetime.fromisoformat(data["expires_at"].replace("Z", "+00:00"))
        lifetime = min(lifetime, int(expires.timestamp() - time.time()))
    if lifetime < 1 or interval > lifetime:
        raise QueryError("expired")
    deadline = time.monotonic() + lifetime
    notify({"code": code, "seconds": lifetime})
    while True:
        time.sleep(min(interval, max(0, deadline - time.monotonic())))
        if time.monotonic() >= deadline:
            raise QueryError("expired")
        status, grant = request(DEVICE + "token", {"device_auth_id": data["device_auth_id"], "user_code": code})
        if status in (403, 404):  # pending, as in the Codex device flow
            continue
        if status in (400, 410) or time.monotonic() >= deadline:
            raise QueryError("expired")
        check(status)
        # Do not exchange a grant after the UI cancelled or disappeared.
        notify({"approved": True})
        return exchange({"grant_type": "authorization_code", "code": grant["authorization_code"],
                         "code_verifier": grant["code_verifier"], "redirect_uri": AUTH + "/deviceauth/callback"})


def save(path, data):
    # A private file, not a device keystore. Never write the ID token or device code.
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=".session-", delete=False) as f:
            tmp = Path(f.name)
            try:
                f.write(json.dumps(data, separators=(",", ":")).encode())
                f.flush()
                os.fsync(f.fileno())
                f.close()
                os.replace(tmp, path)
            finally:
                tmp.unlink(missing_ok=True)
    except OSError:
        raise QueryError("storage") from None


def read_private(path):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as f:
            info = os.fstat(fd)
            if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid() or info.st_nlink != 1
                    or info.st_mode & 0o077 or info.st_size > MAX_SESSION):
                raise QueryError("storage")
            return json.loads(f.read(MAX_SESSION))
    except FileNotFoundError:
        raise QueryError("login") from None
    except (OSError, ValueError, AttributeError, TypeError, QueryError):
        raise QueryError("storage") from None


def load(path):
    try:
        return validate(read_private(path))
    except (AttributeError, TypeError):
        raise QueryError("storage") from None


def clear(path):
    try:
        path.unlink(missing_ok=True)
    except OSError:
        raise QueryError("storage") from None


def usage(session):
    headers = {"Authorization": "Bearer " + session["access_token"]}
    if session.get("account"):
        headers["ChatGPT-Account-Id"] = session["account"]
    return request(USAGE, headers=headers)


# Minutes: (low %, critical %, quiet tail, sample spacing, forecast horizon).
# Durations are seconds except the dictionary key. Zero always alerts.
POLICIES = {
    300: (20, 10, 15 * 60, 300, 30 * 60),
    10080: (30, 15, 6 * 3600, 7200, 24 * 3600),
}
MAX_POINTS = 88


def read_history(path):
    try:
        data = read_private(path)
    except QueryError as error:
        if str(error) == "login":  # No previous snapshot.
            return {}
        raise
    if not isinstance(data, dict):
        raise QueryError("storage")
    return data


def valid_track(track, now):
    if not isinstance(track, dict):
        return False
    points = track.get("points")
    if (type(track.get("reset")) is not int or track["reset"] < 0
            or type(track.get("sent")) is not int or not 0 <= track["sent"] <= 4
            or not isinstance(points, list) or not 1 <= len(points) <= MAX_POINTS):
        return False
    last = 0
    for pair in points:
        if (not isinstance(pair, list) or len(pair) != 2 or not all(type(x) is int for x in pair)
                or not last < pair[0] <= now or not 0 <= pair[1] <= 100):
            return False
        last = pair[0]
    return True


def forecast(points, step):
    """Linear extrapolation from recent continuous samples only, in minutes."""
    now, left = points[-1]
    if not left or len(points) < 3:
        return 0
    start = len(points) - 1
    while start > 0:
        stamp, previous = points[start - 1]
        if (now - stamp > 12 * step or points[start][0] - stamp > 2 * step + 60
                or previous < points[start][1]):
            break
        start -= 1
    span = now - points[start][0]
    drop = points[start][1] - left
    if span < 3 * step or drop < 2 or len(points) - start < 3:
        return 0
    return max(1, round(span * left / (60 * drop)))


def periods(today):
    monday = today - timedelta(days=today.weekday())
    month = today.replace(day=1)
    previous = (month - timedelta(days=1)).replace(day=1)
    def days(start, count):
        return [(start + timedelta(days=i)).isoformat() for i in range(count)]
    return (days(today, 1), days(today - timedelta(days=1), 1),
            days(monday, 7), days(monday - timedelta(days=7), 7),
            days(month, monthrange(month.year, month.month)[1]), days(previous, (month - previous).days))


def prune(records, ranges):
    # A bucket is [daily total, optional 24 hourly totals]; -1 is missing.
    if not isinstance(records, dict):
        return {}
    kept = {}
    for key in ranges[4] + ranges[5]:
        values = records.get(key)
        if (key <= ranges[0][0] and isinstance(values, list) and len(values) in (1, 25)
                and all(type(v) is int and -1 <= v <= 1000000 for v in values)):
            kept[key] = values if key in (ranges[0][0], ranges[1][0]) else values[:1]
    return kept


def calendar_totals(row, records, ranges, local, points):
    # Attribute an observed interval to its end. Never guess across sleep,
    # an offline gap, quota replenishment or the first sample of a new cycle.
    if len(points) >= 2:
        before, after = points[-2:]
        drop = before[1] - after[1]
        if 0 < after[0] - before[0] <= 900 and drop >= 0:
            bucket = records.setdefault(ranges[0][0], [-1])
            if len(bucket) == 1:
                bucket.extend([-1] * 24)
            for index in (0, 1 + local.hour):
                bucket[index] = max(0, bucket[index]) + drop
    row["periods"] = [(records.get(keys[0], [])[1:] or [-1] * 24) for keys in ranges[:2]]
    row["periods"].extend([[records.get(key, [-1])[0] for key in keys] for keys in ranges[2:]])


WORK_ZONE = timezone(timedelta(hours=8))
DEFAULT_WORK = (31, 0, 540, 1080)  # Mon..Sun bits, alternating Saturday, minutes
WEEK_ANCHOR = datetime(2024, 1, 1).date()


def schedule(path):
    try:
        data = read_private(path)
    except QueryError:
        return DEFAULT_WORK
    if not isinstance(data, dict):
        return DEFAULT_WORK
    values = tuple(data.get(k, default) for k, default in zip(
        ("days", "saturday", "workStart", "workEnd"), DEFAULT_WORK))
    if not all(type(v) is int for v in values):
        return DEFAULT_WORK
    mask, alternating, start, end = values
    if not (0 <= mask <= 127 and 0 <= alternating <= 2 and 0 <= start < end <= 1440
            and not start % 30 and not end % 30 and (mask or alternating) and not (alternating and mask & 32)):
        return DEFAULT_WORK
    return values


def work_shares(now, reset, work):
    """Return work minutes before today, today and after today in the actual cycle."""
    if not 0 < reset - now <= 604890:
        return None
    mask, alternating, start, stop = work
    today = datetime.fromtimestamp(now, WORK_ZONE).date()
    end = datetime.fromtimestamp(reset, WORK_ZONE)
    begin = end - timedelta(days=7)
    shares = [0, 0, 0]
    for offset in range(8):
        day = begin.date() + timedelta(days=offset)
        if day.weekday() == 5 and alternating:
            active = ((day - WEEK_ANCHOR).days // 7) % 2 == alternating - 1
        else:
            active = mask & (1 << day.weekday())
        if not active:
            continue
        midnight = datetime.combine(day, datetime.min.time(), WORK_ZONE)
        overlap = min(end, midnight + timedelta(minutes=stop)) - max(begin, midnight + timedelta(minutes=start))
        shares[0 if day < today else 1 if day == today else 2] += max(0, round(overlap.total_seconds() / 60))
    return shares if sum(shares) else None


def workday_reserve(now, reset, work=DEFAULT_WORK):
    shares = work_shares(now, reset, work)
    return round(100 * shares[2] / sum(shares)) if shares else None


def daily_budget(row, track, now, work):
    shares = work_shares(now, row["reset"], work)
    if not shares:
        return None
    past, today, future = shares
    day = datetime.fromtimestamp(now, WORK_ZONE).date().isoformat()
    left = row["left"]
    previous = row.get("previous")
    opening = track.get("opening")
    if track.get("date") != day or type(opening) is not int or not 0 <= opening <= 100:
        # If we missed the day boundary, distribute the first observed balance
        # rather than attributing an unobserved overnight drop to this morning.
        opening = previous[1] if previous and now - previous[0] <= 900 else left
        if past == 0:
            opening = 100
    opening = max(left, opening)
    track.update(date=day, opening=opening)
    # Amounts are hundredths of a percentage point. Freeze the day's allocation
    # until midnight, never re-divide the smaller balance on every refresh.
    allowance = round(opening * 100 * today / (today + future)) if today + future else 0
    row["budget"] = [allowance, (opening - left) * 100]
    # Keep the original cumulative overspend guard even on deficit days.
    return round(100 * future / sum(shares))


def recent_usage(track, now, left):
    # Keep a short independent series: the weekly chart uses two-hour bins.
    data = track.get("recent", [])
    if not valid_track({"points": data, "sent": 0, "reset": 0}, now):
        data = []
    if data and (now - data[-1][0] > 660 or left > data[-1][1]):
        data = []
    if data and now == data[-1][0]:
        data.pop()
    data = [point for point in data if point[0] >= now - 3960]
    if len(data) > 1 and now // 60 == data[-1][0] // 60:
        data.pop()
    data.append([now, left])
    track["recent"] = data
    # Use the last observation at or before the boundary, with a single
    # sampling interval of tolerance. Never interpolate across a missing run.
    return [next((v - left for ts, v in reversed(data) if span <= now - ts <= span + 330), -1)
            for span in (1800, 3600)]


def weekly_level(left, reserve):
    if left == 0:
        return 4
    if reserve - left >= 15 or left <= 5:
        return 3
    if reserve - left >= 5:
        return 2
    return 0


def observe(row, tracks, now, work=DEFAULT_WORK):
    """Advance one reset window. Return only a newly crossed audible level."""
    minutes, reset, left = row["minutes"], row["reset"], row["left"]
    if reset and reset <= now:
        return 0
    low, critical, quiet, step, horizon = POLICIES.get(minutes, (20, 10, 0, 300, 0))
    track = tracks.get(str(minutes))
    if (valid_track(track, now) and 0 < track["reset"] <= now < reset
            and now - track["reset"] <= 86400 and reset - track["reset"] > 90
            and left > track["points"][-1][1]):
        row["recovered"] = True
    # Server reset timestamps can drift by a few seconds between reads.
    if (not valid_track(track, now) or abs(track["reset"] - reset) > 90
            or (reset and track["reset"] <= now) or (not reset and left > low and track["sent"])):
        track = {"reset": reset, "sent": 0, "points": []}
    points = track["points"]
    # Keep the last raw reading for short-interval accounting even when
    # multiple readings share a downsampled chart point.
    if points:
        row["previous"] = points[-1]
    if points and (now == points[-1][0] or (len(points) > 1 and now // step == points[-1][0] // step)):
        points.pop()
    points.append([now, left])
    del points[:-MAX_POINTS]
    tracks[str(minutes)] = track
    eta = forecast(points, step) if reset and horizon else 0
    remaining = reset - now
    level = 0
    row["speed"] = recent_usage(track, now, left)
    reserve = daily_budget(row, track, now, work) if minutes == 10080 else None
    if reserve is not None:
        row["reserve"] = reserve
        level = weekly_level(left, reserve)
        # A new share can make yesterday's overrun safe again. Rearm only
        # levels above that baseline; midnight alone must never make a sound.
        if "previous" in row and track.get("reserve") != reserve:
            baseline = weekly_level(row["previous"][1], reserve)
            track["sent"] = min(track["sent"], baseline)
        track["reserve"] = reserve
    elif left == 0:
        level = 4
    elif left <= critical:
        level = 3
    elif left <= low:
        level = 2
    elif eta and eta * 60 <= horizon and eta * 60 < remaining:
        level = 1
    row.update(points=points, eta=eta, level=level, step=step)
    if level <= track["sent"] or (level < 4 and reset and remaining <= quiet):
        return 0
    track["sent"] = level
    return level


TRANSIENT = {"offline", "timeout", "usage_network"}


def recent_observation(state):
    """Read only window order and time, including pre-upgrade histories."""
    latest = state.get("latest")
    if (isinstance(latest, list) and 2 <= len(latest) <= 3
            and all(type(x) is int for x in latest) and 0 < latest[0] <= 253402300799
            and all(0 <= x <= 525600 for x in latest[1:])):
        return latest
    tracks = {int(k): v["points"][-1][0] for k, v in state.items()
              if k.isascii() and k.isdigit() and len(k) <= 6 and int(k) <= 525600
              and valid_track(v, 253402300799)}
    stamp = max(tracks.values(), default=0)
    return [stamp] + [key for key, t in tracks.items() if t == stamp][:2]


def past_clock(state, now):
    if recent_observation(state)[0] > now:
        return True
    # Older builds may have only daily aggregates after the window expired.
    archive = state.get("days")
    today = datetime.fromtimestamp(now).date().isoformat()
    return isinstance(archive, dict) and any(
        re.fullmatch(r"\d{4}-\d{2}-\d{2}", day) and day > today
        for records in archive.values() if isinstance(records, dict) for day in records)


def offline_summary(path, now):
    """No samples, extrapolations, budget changes or alarms on failed reads."""
    state = read_history(path)
    if past_clock(state, now):
        raise QueryError("clock_skew")
    stamp, *minutes = recent_observation(state)
    local = datetime.fromtimestamp(now)
    ranges = periods(local.date())
    archive = state.get("days", {})
    rows = []
    for duration in minutes:
        key = str(duration)
        track = state.get(key)
        records = prune(archive.get(key), ranges) if isinstance(archive, dict) else {}
        # A reset or a missing window invalidates the balance, not calendar history.
        row = {"minutes": duration, "reset": 0, "left": 0}
        if (valid_track(track, now) and track["points"][-1][0] == stamp
                and (track["reset"] > now or (not track["reset"] and now - stamp < 86400))):
            row.update(points=track["points"], left=track["points"][-1][1],
                       reset=track["reset"], step=POLICIES.get(duration, (0, 0, 0, 300))[3])
        elif not records:
            continue
        calendar_totals(row, records, ranges, local, [])
        rows.append(row)
    if rows:
        return {"cached_at": stamp, "windows": rows}


def monitor(summary, path, now):
    local = datetime.fromtimestamp(now)
    ranges = periods(local.date())
    work = schedule(path.with_name("config.json"))
    try:
        state = read_history(path)
        if past_clock(state, now):
            raise QueryError("clock_skew")
        tracks = {k: v for k, v in state.items() if k.isdigit() and valid_track(v, now)
                  and ((v["reset"] and v["reset"] >= now - 86400) or (not v["reset"] and v["points"][-1][0] > now - 604800))}
        # After reset retain just one reading, for at most a day, to verify
        # recovery after an offline interval. Never present it as a live value.
        for key, track in list(tracks.items()):
            if 0 < track["reset"] <= now:
                tracks[key] = {"reset": track["reset"], "sent": track["sent"], "points": track["points"][-1:]}
        archive = state.get("days", {})
        if not isinstance(archive, dict):
            archive = {}
        rows = summary.get("windows", [])
        keys = list(dict.fromkeys([str(r["minutes"]) for r in rows] + list(tracks) + list(archive)))[:4]
        days = {k: prune(archive.get(k), ranges) for k in keys if k.isdigit()}
        alerts = []
        for row in rows:
            alerts.append(observe(row, tracks, now, work))
            previous = row.pop("previous", None)
            interval = [previous, [now, row["left"]]] if previous else []
            calendar_totals(row, days[str(row["minutes"])], ranges, local, interval)
        stored = {k: tracks[k] for k in keys if k in tracks}
        if any(days.values()):
            stored["days"] = {k: v for k, v in days.items() if v}
        if rows:
            stored["latest"] = [now] + [row["minutes"] for row in rows]
        elif stored:
            latest = recent_observation(state)
            if latest[0] and datetime.fromtimestamp(latest[0]).date().isoformat() >= ranges[5][0]:
                stored["latest"] = latest
        if stored != state or rows:
            save(path, stored)
        if any(alerts):
            summary["alert"] = alerts.index(max(alerts)) + 1
        recovered = [i + 1 for i, row in enumerate(rows) if row.pop("recovered", False)]
        if recovered:
            summary["recovered"] = recovered[0]
    except QueryError as error:
        if str(error) == "clock_skew":
            return {"error": "clock_skew"}
        # Do not repeatedly sound an unrecorded level after a write failure.
        summary["history_error"] = True
        for row in summary.get("windows", []):
            row.pop("recovered", None)
            observe(row, {}, now, work)
    return summary


def run(action, path, notify):
    if action == "check":
        return {"network": [connectivity(AUTH + "/codex/device"), connectivity(USAGE)]}
    history = path.with_name("history.json")
    if action == "logout":
        session = None
        with contextlib.suppress(QueryError):
            session = load(path)
        clear(path)  # Local logout must also work offline.
        clear(history)
        if session:
            try:
                status, _ = request(AUTH + "/oauth/revoke", {"token": session["refresh_token"],
                                    "token_type_hint": "refresh_token", "client_id": CLIENT_ID})
                if not 200 <= status < 300:
                    raise QueryError("local")
            except Exception:
                return {"error": "local"}
        return {"error": "login"}
    if action == "pair":
        if path.exists():
            raise QueryError("storage")
        clear(history)
        session = pair(notify)
        save(path, session)
    else:
        session = load(path)
    try:
        return sync(path, history, session)
    except QueryError as error:
        if str(error) in TRANSIENT:
            now = int(time.time())
            # Prune on failed sync too, except when the clock went backwards.
            monitor({}, history, now)
            cached = offline_summary(history, now)
            if cached:
                return cached
        raise


def sync(path, history, session):
    status, data = usage(session)
    if status == 401:
        try:
            session = exchange({"grant_type": "refresh_token", "refresh_token": session["refresh_token"]}, session)
        except QueryError as error:
            if str(error) == "login":
                clear(path)
                clear(history)
            raise
        save(path, session)
        status, data = usage(session)
        if status == 401:
            clear(path)
            clear(history)
            raise QueryError("login")
    check(status)
    return monitor(usage_summary(data), history, int(time.time()))


def notify(message):
    # Private SOCK_SEQPACKET connection to LVGL. No tokens or device_auth_id.
    os.write(1, json.dumps(message, separators=(",", ":")).encode())
    if message.get("approved") and os.read(0, 1) != b"1":
        raise QueryError("expired")


if __name__ == "__main__":
    if not stat.S_ISSOCK(os.fstat(1).st_mode) or len(sys.argv) != 3:
        sys.exit(2)
    os.umask(0o077)
    try:
        summary = run(sys.argv[1], Path(sys.argv[2]), notify)
    except QueryError as error:
        summary = {"error": str(error)}
    except TimeoutError:
        summary = {"error": "timeout"}
    except OSError:
        summary = {"error": "offline"}
    except Exception:
        summary = {"error": "invalid"}
    notify(summary)
