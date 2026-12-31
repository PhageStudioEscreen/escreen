"""Temporary applicant keys only. No GitHub writes, real accounts or release private keys."""
import base64
import copy
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(TOOLS))
import developer_registry as registry
from pgs_pkg import formats


class RegistryTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        key = self.home/"fixture.key"
        key.write_bytes(formats.openssl("genpkey","-algorithm","Ed25519"))
        der = formats.openssl("pkey","-in",key,"-pubout","-outform","DER")
        self.data = dict(format=registry.FORMAT, login="Fixture", github_id="12345",
                         fingerprint=hashlib.sha256(der).hexdigest(), public_key=base64.b64encode(der).decode())
        formats.sign(self.data,key)
        self.issue = dict(number=42, user=dict(type="User",login="Fixture",id=12345),
                          repository_url="https://api.github.com/repos/PhageStudioEscreen/escreen",
                          body=(registry.HEADER+json.dumps(self.data)+"\n~~~").replace("\n","\r\n"))
        self.record = dict(issue=42,tier="certified",application=self.data)
        self.directory = dict(format="escreen.developers.v1",release=dict(login="Egahp",github_id="57124987"),
                              developers=[self.record])

    def test_application_and_approval(self):
        self.assertEqual(registry.review(self.issue,42),self.data)
        path=self.home/"registry.json"
        path.write_text(json.dumps(dict(self.directory,developers=[])))
        with patch.object(registry,"REGISTRY",path), patch.object(registry,"fetch",return_value=self.data), \
                patch.object(sys,"argv",["tool","approve","42","--tier","certified","--fingerprint","a"*64]):
            with self.assertRaises(ValueError):
                registry.main()
            self.assertFalse(formats.load(path)["developers"])
            sys.argv[-1]=self.data["fingerprint"]
            registry.main()
            self.assertEqual(formats.load(path),self.directory)
            with self.assertRaises(ValueError):
                registry.main()
        self.assertNotIn("PRIVATE KEY",path.read_text())

    def test_author_and_signature_required(self):
        for fields in [dict(pull_request={}),dict(number=41),dict(repository_url="https://example.invalid"),
                       dict(user=dict(self.issue["user"],id=12346)),dict(user=dict(self.issue["user"],login="Other")),
                       dict(body=self.issue["body"].replace("Fixture","Other")),dict(body=self.issue["body"]+" extra")]:
            with self.subTest(fields=list(fields)), self.assertRaises(ValueError):
                registry.review(dict(self.issue,**fields),42)
        for field,value in (("format","escreen.developer.v1"),("github_id","12346"),("fingerprint","0"*64),
                            ("tier","official"),("signature","AA=="),("login",'name"'),("public_key","AAAA")):
            with self.subTest(field=field),self.assertRaises(ValueError):
                registry.verify(dict(self.data,**{field:value}))

    def test_badges_use_the_entire_key_not_an_alias(self):
        for tier,label in (("certified","认证开发者"),("official","官方开发者")):
            row=copy.deepcopy(self.directory)
            row["developers"][0]["tier"]=tier
            generated=registry.render(registry.entries(row))
            self.assertIn(label+" @Fixture",generated)
        for change in (dict(tier="admin"),dict(issue=0)):
            with self.assertRaises(ValueError):
                registry.entries(dict(self.directory,developers=[dict(self.record,**change)]))
        c=self.home/"badge.c"
        c.write_text(registry.render(registry.entries(self.directory))+r'''
#include <assert.h>
#include <stdio.h>
int main(void){
    const developer_t *entry=developer_registry+1;
    assert(developer_lookup(entry->fingerprint)==entry);
    assert(!developer_lookup("Fixture") && !developer_lookup("official"));
    assert(strstr(developer_badge(entry),"认证开发者"));
    char text[180];
    snprintf(text,sizeof(text),"-----BEGIN PUBLIC KEY-----\r\n%s\r\n-----END PUBLIC KEY-----\r\n",entry->spki);
    assert(developer_source(text)==entry);
    text[30]='!';
    assert(!developer_source(text));
    strcpy(text,entry->fingerprint);
    text[63]=text[63]=='0'?'1':'0';
    assert(!developer_lookup(text));
    assert(strstr(developer_badge(developer_lookup(text)),"第三方开发者"));
}
''')
        out=self.home/"check"
        subprocess.run(["cc","-std=c99","-I",TOOLS.parent/"apps/setting/src",c,"-o",out],check=True)
        subprocess.run([out],check=True)


if __name__=="__main__":
    unittest.main()
