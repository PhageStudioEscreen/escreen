# =============================================================================
#  PhageStudio EScreen - 交叉编译环境配置
#
#  用法(任意目录下执行):
#      source env.sh
#      pgs                                          # 全量交叉编译(默认 7 应用)
#      pgs nes                                      # 只编译单个应用
#      pgs PGS_APPS="nes benchmark" build           # 指定应用子集
#      pgs rebuild                                  # 清空重建
#      pgs install DESTDIR=<rootfs目录>             # 安装(Buildroot target 等)
#
#  目录约定(强制):本仓库(escreen)与 Rockchip SDK 必须同级:
#      <root>/escreen/    本仓库(env.sh 所在位置)
#      <root>/sdk/        Rockchip SDK(内含 buildroot/)
#
#  前置条件:SDK 已至少构建过一次(buildroot output/ 里有工具链)。
# =============================================================================

# 通过 BASH_SOURCE 定位脚本自身目录,support 从任意位置 source
_escreen_env_self="${BASH_SOURCE[0]:-$0}"
_escreen_env_home="$(cd "$(dirname "$_escreen_env_self")" && pwd)"
_escreen_sdk_home="$(cd "$_escreen_env_home/../sdk" 2>/dev/null && pwd)"

# ---- 目录约定检查:escreen 与 sdk 必须同级 ------------------------------------
if [ -z "$_escreen_sdk_home" ] || [ ! -d "$_escreen_sdk_home/buildroot" ]; then
    echo "env.sh: 错误 - 未在 $_escreen_env_home/../sdk 找到 Rockchip SDK。" >&2
    echo "env.sh: 约定 escreen 与 sdk 必须位于同级目录:" >&2
    echo "env.sh:   <root>/escreen/  <root>/sdk/" >&2
    unset _escreen_env_self _escreen_env_home _escreen_sdk_home
    return 1 2>/dev/null || exit 1
fi

# ---- 定位 buildroot output(优先 output/latest 软链,否则扫描含工具链的目录)---
_escreen_br_out=""
_escreen_br_output="$_escreen_sdk_home/buildroot/output"
# A host-only Buildroot invocation also moves latest. Prefer a complete
# toolchain, then the board's canonical output, without rewriting the link.
for _d in "$_escreen_br_output/latest" "$_escreen_br_output/rockchip_rk3506_pgs" "$_escreen_br_output"/*/; do
    [ -d "$_d" ] || continue
    _gcc="$_d/host/bin/arm-buildroot-linux-gnueabihf-gcc"
    if [ -x "$_gcc" ] && [ -x "$_d/host/bin/cmake" ] &&
       [ -d "$_d/staging/usr/include" ] && [ -d "$_d/staging/usr/lib" ]; then
        _escreen_br_out="$(cd "$_d" && pwd -P)"
        break
    fi
    # Keep partial builds discoverable for doctor and non-build CLI actions.
    if [ -z "$_escreen_br_out" ] && { [ -x "$_gcc" ] || [ "$_d" = "$_escreen_br_output/latest" ]; }; then
        _escreen_br_out="$(cd "$_d" && pwd -P)"
    fi
done

if [ -z "$_escreen_br_out" ]; then
    echo "env.sh: 错误 - $_escreen_br_output 下没有可用的构建输出(工具链)。" >&2
    echo "env.sh: 请先构建 SDK(在 sdk/ 下执行 ./build.sh),或至少完成一次" >&2
    echo "env.sh: buildroot 配置,使 host/bin 下生成 arm 交叉工具链。" >&2
    unset _escreen_env_self _escreen_env_home _escreen_sdk_home \
          _escreen_br_output _escreen_br_out _d _gcc
    return 1 2>/dev/null || exit 1
fi

# ---- 导出环境变量 --------------------------------------------------------------
export ESCREEN_HOME="$_escreen_env_home"
export ESCREEN_SDK="$_escreen_sdk_home"
export ESCREEN_BR_OUTPUT="$_escreen_br_out"
export ESCREEN_CMAKE="$_escreen_br_out/host/bin/cmake"
export ESCREEN_CC="$_escreen_br_out/host/bin/arm-buildroot-linux-gnueabihf-gcc"
export ESCREEN_STAGING="$_escreen_br_out/staging"

# host/bin 进 PATH(cmake、strip、readelf 等工具可直接用)
case ":$PATH:" in
    *":$_escreen_br_out/host/bin:"*) ;;
    *) export PATH="$_escreen_br_out/host/bin:$PATH" ;;
esac

unset _escreen_env_self _escreen_env_home _escreen_sdk_home \
      _escreen_br_output _escreen_br_out _d _gcc

# ---- pgs:交叉编译封装函数 ------------------------------------------------------
# 把工具链参数传给 escreen 的封装 Makefile,其余参数原样透传。
# 例:pgs / pgs nes / pgs rebuild / pgs install DESTDIR=$ESCREEN_BR_OUTPUT/target
#     pgs clean          删除整个 build 目录
#     pgs clean nes      只删 nes 的产物(自动转成 make clean-nes)
pgs() {
    # Keep all Make targets (including install/clean) on the original path.
    case "${1:-}" in
        capabilities|doctor|check|app-info|developer-key|device|package|dev-package|--json|--version|--help|-h)
            "$ESCREEN_HOME/tools/escreen" "$@"
            return $?
            ;;
    esac
    if [ ! -x "$ESCREEN_CC" ]; then
        echo "pgs: 工具链不存在: $ESCREEN_CC (source env.sh 后 SDK 是否已构建?)" >&2
        return 1
    fi
    # `pgs clean <app>` -> `pgs clean-<app>` (single-app clean). A bare
    # `pgs clean` (no second arg) still removes the whole build directory.
    local args=("$@")
    if [ "${args[0]}" = "clean" ] && [ -n "${args[1]}" ]; then
        args=("clean-${args[1]}" "${args[@]:2}")
    fi
    make --no-print-directory -C "$ESCREEN_HOME" \
        CMAKE="$ESCREEN_CMAKE" \
        CC="$ESCREEN_CC" \
        STAGING_DIR="$ESCREEN_STAGING" \
        PREFIX=/usr \
        "${args[@]}"
}

cat <<EOF
escreen 交叉编译环境已就绪:
  ESCREEN_HOME     = $ESCREEN_HOME
  ESCREEN_SDK      = $ESCREEN_SDK
  ESCREEN_BR_OUTPUT= $ESCREEN_BR_OUTPUT
  编译器           = $ESCREEN_CC
  staging          = $ESCREEN_STAGING

用 pgs 命令构建:
  pgs capabilities --json                   # 编译端 CLI 能力（不访问设备）
  pgs check                                  # 离线校验所有应用，或 pgs check template
  pgs device --help                         # 已授权的 BoardDuet 设备
  pgs                                       # 全量(默认应用)
  pgs nes                                   # 单应用
  pgs clean                                 # 删除整个 build 目录
  pgs clean nes                             # 只删 nes 的产物
  pgs install DESTDIR=$ESCREEN_BR_OUTPUT/target   # 安装到 target
EOF
