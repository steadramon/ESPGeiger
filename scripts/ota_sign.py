#!/usr/bin/env python3
"""Sign firmware-update manifests into the `ota` tree (design v2, sections 3 and 5).

Run by .github/workflows/ota-sign.yml, or by hand with a key file:

  ota_sign.py publish --tree OTA --key KEY.pem --root-header FwUpdate.h \
      --version 0.15.0 --channel stable --days 7 --assets DIR
  ota_sign.py pause   --tree OTA --key KEY.pem --root-header FwUpdate.h --version 0.15.0
  ota_sign.py resign  --tree OTA --key KEY.pem --root-header FwUpdate.h --old-cert DIR   (after a new m/key;
                      DIR holds the key and key.sig from before)
  ota_sign.py assets  --version 0.15.0 --envs all < release.json
  ota_sign.py selftest

The tree holds m/<env>, m/<env>.sig, m/p/<env>, m/p/<env>.sig, m/key, m/key.sig.
m/key and m/key.sig come from the offline root and are never written here: make the branch once by hand,
`git init seed; cd seed; git checkout -b ota; mkdir m; cp KEYS/m/key KEYS/m/key.sig m/; git add m; git commit`,
then push it as branch ota.
m/index and m/index.sig (signed with ctx EGFW-IDX1, signer only) list the envs per channel and every pulled or
recalled build (env, version, sha); the list only grows and publish refuses those builds.
Every run signs every manifest on both channels with one new seq. Before signing, the manifests the live server
serves (fetched by the workflow into --served DIR) must not be ahead of the tree, and the clock must be within
CLOCK_SLACK of the server's Date; --skip-live-check turns both off.
Every manifest on the tree is read and its signature verified (under the m/key certificate, or the old
one for resign) before anything is signed, and every new one is verified before the tree is touched.
Python 3 stdlib and an OpenSSL >= 3.5 (SLH-DSA) (OTA_OPENSSL names the command, default openssl).
"""
import argparse
import email.utils
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import time

CTX_MAN = "EGFW-MAN1"
CTX_KEY = "EGFW-KEY1"
CTX_IDX = "EGFW-IDX1"   # the signer's own index, the firmware never reads it
IDX_MAX = 262144   # the fw mirror caps it the same
SIG_LEN = 7856
PUB_LEN = 32
MAN_MAX = 768     # FWU_MANIFEST_MAX
CERT_MAX = 256    # FWU_CERT_MAX
DAYS_MAX = 60     # FWU_DAYS_MAX
PROMOTE_DAYS = 0  # a promoted preview manifest, preview is normally days=0
CLOCK_SLACK = 600  # s the runner's clock may be off the server's Date
# test builds are not offered over the air
NOT_OTA = re.compile(r"_test(pulse|pulseint|serial)?$")
# OpenSSL's SubjectPublicKeyInfo prefix for SLH-DSA-SHA2-128s, then the 32 key bytes
SPKI = bytes.fromhex("3030300b0609608648016503040314032100")

PART = r"(0|[1-9][0-9]{0,3})"
# every one is used with fullmatch: a `$` would let "abc\n" through
VER_RE = re.compile(r"%s\.%s\.%s(?:-(rc|a)%s)?" % (PART, PART, PART, PART))
ENV_RE = re.compile(r"[a-z0-9_]{1,40}")
HEX_RE = re.compile(r"[0-9a-f]{64}")
DEC_RE = re.compile(r"(0|[1-9][0-9]{0,9})")
KEY_RE = re.compile(r"[a-z0-9_]{1,16}")
SPEC_RE = re.compile(r"[a-z0-9_ ,]*")
KNOWN = ("fwm", "chan", "seq", "env", "ver", "size", "sha", "pub", "days", "state", "kid",
         "prev", "prevsize", "prevsha")
STATES = ("live", "pause", "pull", "recall")


class Refuse(Exception):
    pass


# ---- versions, the same order as the firmware: 1.2.3-a1 < 1.2.3-rc1 < 1.2.3

def ver_key(v):
    m = VER_RE.fullmatch(v)
    if not m:
        raise Refuse("bad version %r" % v)
    a, b, c, kind, n = m.groups()
    return (int(a), int(b), int(c), {"a": 0, "rc": 1, None: 2}[kind], int(n or 0))


def cmp_ver(a, b):
    x, y = ver_key(a), ver_key(b)
    return (x > y) - (x < y)


# ---- openssl

def ossl(args, tmp, inp=None):
    cmd = shlex.split(os.environ.get("OTA_OPENSSL", "openssl")) + args
    r = subprocess.run(cmd, input=inp, capture_output=True, cwd=tmp)
    if r.returncode != 0:
        raise Refuse("openssl %s failed: %s" % (args[0], r.stderr.decode("ascii", "replace").strip()[:200]))
    return r.stdout


def pub_of_key(key, tmp):
    der = ossl(["pkey", "-in", key, "-pubout", "-outform", "DER"], tmp)
    if len(der) != len(SPKI) + PUB_LEN or not der.startswith(SPKI):
        raise Refuse("the key is not an SLH-DSA-SHA2-128s key")
    return der[len(SPKI):]


def pem_of_pub(pub, tmp, name="pub"):
    p = os.path.join(tmp, name + ".der")
    out = os.path.join(tmp, name + ".pem")
    with open(p, "wb") as f:
        f.write(SPKI + pub)
    ossl(["pkey", "-pubin", "-inform", "DER", "-in", p, "-pubout", "-out", out], tmp)
    return out


def sign(key, data, ctx, tmp):
    m, s = os.path.join(tmp, "msg"), os.path.join(tmp, "sig")
    with open(m, "wb") as f:
        f.write(data)
    ossl(["pkeyutl", "-sign", "-inkey", key, "-in", m, "-out", s, "-pkeyopt", "context-string:" + ctx], tmp)
    with open(s, "rb") as f:
        sig = f.read()
    if len(sig) != SIG_LEN:
        raise Refuse("signature is %d bytes, want %d" % (len(sig), SIG_LEN))
    return sig


def verify(pem, data, sig, ctx, tmp):
    m, s = os.path.join(tmp, "vmsg"), os.path.join(tmp, "vsig")
    with open(m, "wb") as f:
        f.write(data)
    with open(s, "wb") as f:
        f.write(sig)
    cmd = shlex.split(os.environ.get("OTA_OPENSSL", "openssl")) + [
        "pkeyutl", "-verify", "-pubin", "-inkey", pem, "-in", m, "-sigfile", s,
        "-pkeyopt", "context-string:" + ctx]
    return subprocess.run(cmd, capture_output=True, cwd=tmp).returncode == 0


# ---- the text of a manifest, the firmware's rules (FwUpdate.cpp scan, manifest_fill)

def split_lines(text, cap, known):
    if not text or len(text) > cap:
        raise Refuse("empty or over %d bytes" % cap)
    for ch in text:
        if ch != "\n" and not (0x20 <= ord(ch) <= 0x7E):
            raise Refuse("a byte that is not printable ASCII or LF")
    if not text.endswith("\n"):
        raise Refuse("no LF at the end")
    kv = {}
    for line in text[:-1].split("\n"):
        k, eq, v = line.partition("=")
        if not eq or not KEY_RE.fullmatch(k) or not (1 <= len(v) <= 255):
            raise Refuse("bad line %r" % line[:40])
        if k in known and k in kv:
            raise Refuse("duplicate key " + k)
        if k in known:
            kv[k] = v
    return kv


def dec(kv, k):
    v = kv.get(k)
    if v is None or not DEC_RE.fullmatch(v) or int(v) > 0xFFFFFFFF:
        raise Refuse("%s is not a decimal number" % k)
    return int(v)


def parse_manifest(text, env, chan, kid):
    kv = split_lines(text, MAN_MAX, KNOWN)
    for k in ("fwm", "chan", "seq", "env", "ver", "size", "sha", "pub", "days", "state", "kid"):
        if k not in kv:
            raise Refuse("missing " + k)
    if dec(kv, "fwm") != 1:
        raise Refuse("fwm is not 1")
    if kv["env"] != env or kv["chan"] != chan:
        raise Refuse("env or chan is not %s/%s" % (env, chan))
    m = {"seq": dec(kv, "seq"), "pub": dec(kv, "pub"), "size": dec(kv, "size"),
         "days": dec(kv, "days"), "kid": dec(kv, "kid")}
    if m["seq"] == 0 or m["size"] == 0 or m["kid"] == 0 or m["days"] > DAYS_MAX:
        raise Refuse("a number is out of range")
    if kid is not None and m["kid"] != kid:
        raise Refuse("kid is not %d" % kid)
    if not HEX_RE.fullmatch(kv["sha"]):
        raise Refuse("sha is not 64 hex")
    ver_key(kv["ver"])
    if kv["state"] not in STATES:
        raise Refuse("bad state")
    m.update(ver=kv["ver"], sha=kv["sha"], state=kv["state"], prev=None, prevsize=None, prevsha=None)
    if any(k in kv for k in ("prev", "prevsize", "prevsha")):
        if not all(k in kv for k in ("prev", "prevsize", "prevsha")):
            raise Refuse("prev, prevsize and prevsha come together")
        m["prev"], m["prevsize"], m["prevsha"] = kv["prev"], dec(kv, "prevsize"), kv["prevsha"]
        if m["prevsize"] == 0 or not HEX_RE.fullmatch(m["prevsha"]) or cmp_ver(m["prev"], m["ver"]) >= 0:
            raise Refuse("bad prev")
    return m


def manifest_text(env, chan, m):
    t = "fwm=1\nchan=%s\nseq=%d\nenv=%s\nver=%s\nsize=%d\nsha=%s\npub=%d\ndays=%d\nstate=%s\n" % (
        chan, m["seq"], env, m["ver"], m["size"], m["sha"], m["pub"], m["days"], m["state"])
    if m["prev"]:
        t += "prev=%s\nprevsize=%d\nprevsha=%s\n" % (m["prev"], m["prevsize"], m["prevsha"])
    t += "kid=%d\n" % m["kid"]
    parse_manifest(t, env, chan, m["kid"])   # what we write must pass what a board reads
    return t


# ---- the tree

def mrel(chan, env):
    return "m/" + env if chan == "stable" else "m/p/" + env


def other(chan):
    return "preview" if chan == "stable" else "stable"


def window_past(m, now):   # every board's moment has come, live opens it to all at once
    return m["pub"] + m["days"] * 86400 <= now


def read_file(path):
    with open(path, "rb") as f:
        return f.read()


# FwUpdate.h: "#define FWU_ROOT_PUB \" then {0x3d, ...}, 32 bytes over two lines
ROOT_RE = re.compile(r"#define FWU_ROOT_PUB *\\\n *\{((?:0x[0-9a-f]{2}, *(?:\\\n *)?){31}0x[0-9a-f]{2})\}\n")


def root_from_header(path):
    """The root public key the firmware is built with"""
    found = ROOT_RE.findall(read_file(path).decode("latin-1"))
    if len(found) != 1:
        raise Refuse("%s: no single FWU_ROOT_PUB" % path)
    root = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", found[0]))
    if not any(root):
        raise Refuse("%s: FWU_ROOT_PUB is the zero placeholder" % path)
    return root


def read_cert(kp, sp, root, tmp, name):
    """A server certificate: fwk, kid, kpub and nothing else, signed by the compiled-in root.
    Returns (kid, kpub bytes)."""
    if not os.path.isfile(kp) or not os.path.isfile(sp):
        raise Refuse("no %s and %s.sig: the offline root puts them there by hand" % (name, name))
    text, sig = read_file(kp), read_file(sp)
    try:
        t = text.decode("ascii")
        kv = split_lines(t, CERT_MAX, ("fwk", "kid", "kpub"))
    except (UnicodeDecodeError, Refuse) as e:
        raise Refuse("%s: %s" % (name, e))
    # a scope line is not ours (it is the alpha key)
    if {l.partition("=")[0] for l in t.split("\n") if l} != {"fwk", "kid", "kpub"}:
        raise Refuse("%s has keys other than fwk, kid, kpub" % name)
    if kv.get("fwk") != "1" or not DEC_RE.fullmatch(kv.get("kid", "")) or int(kv["kid"]) == 0:
        raise Refuse("%s: bad fwk or kid" % name)
    if not HEX_RE.fullmatch(kv.get("kpub", "")):
        raise Refuse("%s: bad kpub" % name)
    if not verify(pem_of_pub(root, tmp, "root"), text, sig, CTX_KEY, tmp):
        raise Refuse("%s.sig does not verify under the root in the firmware" % name)
    return int(kv["kid"]), bytes.fromhex(kv["kpub"])


RESERVED = ("key", "p", "index")   # names in m/ that are not envs


def chan_files(tree, chan):
    """(env names with a file in one channel's dir, names ignored). Only names that cannot be an env
    (README.md, x.sig.bak, x.new) are ignored; anything named like an env counts and must be whole."""
    d = os.path.join(tree, "m" if chan == "stable" else "m/p")
    if not os.path.isdir(d):
        return [], []
    envs, ignored = set(), []
    for n in sorted(os.listdir(d)):
        full = os.path.join(d, n)
        if chan == "stable" and n in ("key", "key.sig", "index", "index.sig") or (chan == "stable" and n == "p" and os.path.isdir(full)):
            continue
        base = n[:-4] if n.endswith(".sig") else n
        if not ENV_RE.fullmatch(base) or base in RESERVED or not os.path.isfile(full):
            ignored.append(mrel(chan, n))
        else:
            envs.add(base)
    return sorted(envs), ignored


def load_tree(tree, cert, old, tmp):
    """Every manifest on the tree, read, parsed, and its signature verified. {(chan, env): manifest}.
    cert = (kid, pem). old = (kid, pem) of the certificate before it, only for resign.
    A manifest above the certificate's kid is refused, one below it only with its own old certificate.
    An env-named file that is not a whole signed manifest is refused, not skipped."""
    kid, pem = cert
    out = {}
    for chan in ("stable", "preview"):
        envs, ignored = chan_files(tree, chan)
        for n in ignored:
            print("ignored on the tree: " + n)
        for e in envs:
            p = os.path.join(tree, mrel(chan, e))
            where = mrel(chan, e)
            if not os.path.isfile(p) or not os.path.isfile(p + ".sig"):
                raise Refuse("%s: the manifest or its .sig is missing" % where)
            try:
                raw = read_file(p)
                m = parse_manifest(raw.decode("ascii"), e, chan, None)
            except (Refuse, UnicodeDecodeError) as ex:
                raise Refuse("%s: %s" % (where, ex))
            sig = read_file(p + ".sig")
            if m["kid"] > kid:
                raise Refuse("%s: kid %d is above the certificate's kid %d" % (where, m["kid"], kid))
            if m["kid"] == kid:
                use = pem
            elif old and m["kid"] == old[0]:
                use = old[1]
            else:
                raise Refuse("%s: signed with kid %d, m/key is kid %d: run action resign first "
                             "(script: resign --old-cert DIR, DIR holds the key and key.sig from before)"
                             % (where, m["kid"], kid))
            if len(sig) != SIG_LEN or not verify(use, raw, sig, CTX_MAN, tmp):
                raise Refuse("%s: the signature on the tree does not verify (edited by hand?)" % where)
            out[(chan, e)] = m
    return out


def index_text(seq, kid, envs, recalled):
    """envs = {"stable": set, "preview": set}. Plain lines, sorted."""
    t = "idx=1\nseq=%d\nkid=%d\n" % (seq, kid)
    for chan in ("stable", "preview"):
        t += "".join("%s=%s\n" % (chan, e) for e in sorted(envs[chan]))
    t += "".join("recalled=%s %s %s\n" % r for r in sorted(recalled))
    if len(t) > IDX_MAX:
        raise Refuse("m/index is over %d bytes" % IDX_MAX)
    return t


def parse_index(text):
    if len(text) > IDX_MAX or not text.endswith("\n"):
        raise Refuse("m/index: too long or no LF at the end")
    out = {"seq": None, "kid": None, "stable": set(), "preview": set(), "recalled": set()}
    for i, line in enumerate(text[:-1].split("\n")):
        k, eq, v = line.partition("=")
        if not eq or any(not (0x20 <= ord(c) <= 0x7E) for c in line):
            raise Refuse("m/index: bad line %r" % line[:40])
        if i == 0:
            if line != "idx=1":
                raise Refuse("m/index: not idx=1")
        elif k in ("seq", "kid"):
            if out[k] is not None or not DEC_RE.fullmatch(v) or int(v) == 0:
                raise Refuse("m/index: bad " + k)
            out[k] = int(v)
        elif k in ("stable", "preview"):
            if not ENV_RE.fullmatch(v) or v in out[k]:
                raise Refuse("m/index: bad env %r" % v[:40])
            out[k].add(v)
        elif k == "recalled":
            f = v.split(" ")
            if len(f) != 3 or not ENV_RE.fullmatch(f[0]) or not HEX_RE.fullmatch(f[2]):
                raise Refuse("m/index: bad recalled line")
            ver_key(f[1])
            out["recalled"].add(tuple(f))
        else:
            raise Refuse("m/index: unknown key %r" % k[:20])
    if out["seq"] is None or out["kid"] is None:
        raise Refuse("m/index: no seq or kid")
    return out


def read_capped(path, cap):
    if os.path.getsize(path) > cap:
        raise Refuse("%s is over %d bytes" % (path, cap))
    return read_file(path)


def check_index(raw, sig, pems, maxkid, tmp, what):
    """Parse an index and verify it with the key its kid names. Anything short of that is a refusal."""
    try:
        ix = parse_index(raw.decode("ascii"))
    except UnicodeDecodeError:
        raise Refuse("%s is not ASCII" % what)
    except Refuse as e:
        raise Refuse("%s: %s" % (what, e))
    if ix["kid"] > maxkid:
        raise Refuse("%s: kid %d is above the certificate's kid %d" % (what, ix["kid"], maxkid))
    if ix["kid"] not in pems:
        raise Refuse("%s: signed with kid %d, which we do not hold (resign first?)" % (what, ix["kid"]))
    if len(sig) != SIG_LEN or not verify(pems[ix["kid"]], raw, sig, CTX_IDX, tmp):
        raise Refuse("%s: the signature does not verify" % what)
    return ix


def load_index(tree, T, pems, maxkid, tmp):
    """The tree's index, verified, and consistent with the manifests on the tree. None only for an empty tree
    (the very first publish)."""
    kp, sp = os.path.join(tree, "m/index"), os.path.join(tree, "m/index.sig")
    if not os.path.isfile(kp) or not os.path.isfile(sp):
        if T or os.path.exists(kp) or os.path.exists(sp):
            raise Refuse("m/index or m/index.sig is missing from a tree that has manifests (deleted by hand?)")
        return None
    ix = check_index(read_capped(kp, IDX_MAX), read_file(sp), pems, maxkid, tmp, "m/index")
    for chan in ("stable", "preview"):
        have = {e for c, e in T if c == chan}
        if have != ix[chan]:
            diff = sorted(have ^ ix[chan])[0]
            raise Refuse("m/index and the tree disagree on %s about %s (an env deleted or added by hand?)" % (chan, diff))
    return ix


# ---- what the server serves now (the workflow fetches, this judges)

INDEX_PATHS = ("m/index", "m/index.sig")


def read_status(a):
    st = {}
    for line in open(os.path.join(a.served, "STATUS")).read().split("\n"):
        if line:
            k, _, v = line.partition(" ")
            st[k] = v
    return st


def served_envs(tree, spec, assets, version, served=None):
    """Every env to ask the server about: the tree's, the signed index's (the tree's and the served copy's),
    this run's bins and named envs."""
    envs = set(e for c in ("stable", "preview") for e in chan_files(tree, c)[0])
    if spec.strip() not in ("", "all"):
        envs |= set(want_envs(spec, []))
    if assets and os.path.isdir(assets) and version:
        rx = re.compile(r"([a-z0-9_]+)-firmware\.v%s\.bin" % re.escape(version))
        envs |= {m.group(1) for m in (rx.fullmatch(n) for n in os.listdir(assets)) if m}
    p = os.path.join(served or "", "m/index")
    if served and os.path.isfile(p):
        try:   # only names to ask for, live_check refuses the file if it is not good
            ix = parse_index(read_capped(p, IDX_MAX).decode("ascii"))
            envs |= ix["stable"] | ix["preview"]
        except (Refuse, UnicodeDecodeError):
            pass
    return sorted(envs)


def served_paths(envs):
    out = []
    for e in envs:
        for chan in ("stable", "preview"):
            out += [mrel(chan, e), mrel(chan, e) + ".sig"]
    return out


def clock_check(a, now):
    """The seq is this clock: one far ahead parks every board's key slot and this signer until then.
    The server's Date (the workflow keeps its headers in --served DIR/HEAD) is a second clock."""
    if a.skip_live:
        return
    try:
        head = read_capped(os.path.join(a.served, "HEAD"), 4096).decode("latin-1")
        d = [ln.split(":", 1)[1] for ln in head.split("\n") if ln.lower().startswith("date:")][-1]
        t = int(email.utils.parsedate_to_datetime(d.strip()).timestamp())
    except (OSError, TypeError, ValueError, IndexError):
        raise Refuse("no server Date to check the clock against (down? use skip_live_check to go on)")
    if abs(now - t) > CLOCK_SLACK:
        raise Refuse("the clock (%d) is %d s off the server's Date (%d)" % (now, now - t, t))


def live_check(a, T, idx, pems, maxkid, tmp):
    """What fw.espgeiger.com serves must not be ahead of the tree, and must be whole: a half pair, a pair that
    does not verify or a key we do not hold is a refusal, not a skip. 404 is nothing served; the mirror is
    behind the branch, so served below the tree is normal."""
    if a.skip_live:
        print("WARNING: the live check was skipped")
        return
    if not a.served:
        raise Refuse("needs --served DIR from the workflow's fetch, or --skip-live-check")
    st = read_status(a)

    def status(p):
        if p not in st:
            raise Refuse("no answer recorded for %s" % p)
        if st[p] not in ("200", "404"):
            raise Refuse("the server answered %s for %s (down? use skip_live_check to go on)" % (st[p], p))
        return st[p]

    def pair(p):   # (manifest bytes, sig bytes) or None when nothing is served
        cm, cs = status(p), status(p + ".sig")
        if cm == "404" and cs == "404":
            return None
        if cm != "200" or cs != "200":
            raise Refuse("the server serves only one of %s and its .sig" % p)
        return read_capped(os.path.join(a.served, p), IDX_MAX if p == "m/index" else MAN_MAX), \
            read_file(os.path.join(a.served, p + ".sig"))

    got = pair("m/index")
    if got:
        si = check_index(got[0], got[1], pems, maxkid, tmp, "the served m/index")
        if idx is None:
            raise Refuse("the server has an m/index, the tree has none")
        if si["seq"] > idx["seq"]:
            raise Refuse("the served m/index is at seq %d, above the tree's %d (a rolled-back tree?)" % (si["seq"], idx["seq"]))
        for k in ("recalled", "stable", "preview"):
            lost = si[k] - idx[k]
            if lost:
                raise Refuse("the tree's m/index lacks %s the server's has: %s" % (
                    k, " ".join(sorted(lost)[0]) if k == "recalled" else sorted(lost)[0]))
    for p in served_paths(served_envs(os.path.abspath(a.tree), a.envs, a.assets, a.version, a.served)):
        if p.endswith(".sig"):
            continue
        got = pair(p)
        if not got:
            continue
        chan = "preview" if p.startswith("m/p/") else "stable"
        env = p.split("/")[-1]
        try:
            m = parse_manifest(got[0].decode("ascii"), env, chan, None)
        except (Refuse, UnicodeDecodeError) as e:
            raise Refuse("the server serves %s and it does not parse: %s" % (p, e))
        if m["kid"] > maxkid:
            raise Refuse("the server serves %s with kid %d, above the certificate's" % (p, m["kid"]))
        if m["kid"] not in pems:
            raise Refuse("the server serves %s signed with kid %d, which we do not hold" % (p, m["kid"]))
        if len(got[1]) != SIG_LEN or not verify(pems[m["kid"]], got[0], got[1], CTX_MAN, tmp):
            raise Refuse("the server serves %s and its signature does not verify" % p)
        t = T.get((chan, env))
        if t is None:
            raise Refuse("the server serves a signed %s that the tree does not have (a deleted env?)" % p)
        if m["seq"] > t["seq"]:
            raise Refuse("the server serves %s at seq %d, above the tree's %d (a rolled-back tree?)"
                         % (p, m["seq"], t["seq"]))


# ---- what each action does to one env

def want_envs(spec, have):
    if not SPEC_RE.fullmatch(spec):
        raise Refuse("bad envs %r" % spec[:40])
    if spec.strip() in ("", "all"):
        return sorted(have)
    out = sorted(set(re.split(r"[\s,]+", spec.strip())))
    for e in out:
        if not ENV_RE.fullmatch(e):
            raise Refuse("bad env name %r" % e)
    return out


def prev_from(cur):
    """What a new version takes as prev: the last version that was live. A paused, pulled or recalled
    build never becomes prev, it passes its own prev on."""
    if cur is None:
        return None, None, None
    if cur["state"] == "live":
        return cur["ver"], cur["size"], cur["sha"]
    return cur["prev"], cur["prevsize"], cur["prevsha"]


def is_image(data, ver, env, root):
    """A release image holds its version and its env name as whole strings, and the root key."""
    return bool(data) and b"\0" + ver.encode() + b"\0" in data and b"\0" + env.encode() + b"\0" in data \
        and root in data


def do_publish(a, T, now, kid):
    if not re.fullmatch(r"[0-9.]+(-rc[0-9]+)?", a.version):
        raise Refuse("publish takes X.Y.Z or X.Y.Z-rcN, alphas are LAN only")
    ver_key(a.version)
    if a.channel == "stable" and "-rc" in a.version:
        raise Refuse("an RC goes to preview, not stable")
    if a.days is None:
        raise Refuse("publish needs days")
    if a.channel == "stable" and a.days == 0:
        raise Refuse("a stable publish needs days 1 or more; to open it to every board, run days 0 after")
    rx = re.compile(r"([a-z0-9_]+)-firmware\.v%s\.bin" % re.escape(a.version))
    have = {}
    for n in os.listdir(a.assets):
        m = rx.fullmatch(n)
        if m:
            have[m.group(1)] = os.path.join(a.assets, n)
    leave = sorted(set(a.leave.split())) if a.leave else []
    on_tree = sorted(e for c, e in T if c == a.channel)
    if a.envs.strip() in ("", "all"):
        # an env already on this channel with no bin is not skipped by accident (assets may still be uploading)
        missing = [e for e in on_tree if e not in have and e not in leave]
        if missing:
            raise Refuse("no bin for %s, which is on %s (still uploading? name them in leave to skip)"
                         % (" ".join(missing), a.channel))
        for e in leave:
            if e in have or e not in on_tree:
                raise Refuse("leave names %s, which has a bin or is not on %s" % (e, a.channel))
        envs = sorted(have)
    else:
        if leave:
            raise Refuse("leave only goes with envs all")
        envs = want_envs(a.envs, have)
    if not envs:
        raise Refuse("no bins for %s in %s" % (a.version, a.assets))
    for e in envs:
        if e not in have:
            raise Refuse("no bin for %s %s" % (e, a.version))
    oc = other(a.channel)
    out = {}   # (chan, env) -> manifest dict
    for e in envs:
        data = read_file(have[e])
        sha = hashlib.sha256(data).hexdigest()
        if not is_image(data, a.version, e, a.root):
            raise Refuse("%s is not a release image: no whole version string, env name or root key inside" % e)
        for _, rv, rs in (r for r in a.recalled if r[0] == e):
            if rv == a.version or rs == sha:
                raise Refuse("%s: %s was pulled or recalled (m/index), it is not published again" % (e, rv))
        cur, oth = T.get((a.channel, e)), T.get((oc, e))
        if cur and cmp_ver(a.version, cur["ver"]) <= 0:
            raise Refuse("%s: %s is not above %s on %s (a version never goes down; same version: use days or live)"
                         % (e, a.version, cur["ver"], a.channel))
        if oth and oth["ver"] == a.version and oth["sha"] != sha:
            raise Refuse("%s: %s has another sha on %s, one sha per version" % (e, a.version, oc))
        if oth and oth["ver"] == a.version and oth["state"] in ("pull", "recall"):
            raise Refuse("%s: %s was %s on %s, it is not published again" % (e, a.version, oth["state"], oc))
        if a.channel == "preview" and oth and cmp_ver(a.version, oth["ver"]) < 0:
            raise Refuse("%s: preview %s would be behind stable %s" % (e, a.version, oth["ver"]))
        pv, ps, ph = prev_from(cur)
        m = dict(seq=now, pub=now, size=len(data), sha=sha, days=a.days, kid=kid, ver=a.version,
                 state="pause" if a.paused else "live", prev=pv, prevsize=ps, prevsha=ph)
        out[(a.channel, e)] = m
        # publishing to stable brings preview up to the same image, it is never behind stable
        if a.channel == "stable" and (oth is None or cmp_ver(oth["ver"], a.version) < 0):
            pv, ps, ph = prev_from(oth)
            out[("preview", e)] = dict(m, days=PROMOTE_DAYS, prev=pv, prevsize=ps, prevsha=ph)
    return out


def do_state(a, T, now, kid):
    on = sorted(e for c, e in T if c == a.channel)
    if a.envs.strip() in ("", "all"):
        envs = [e for e in on if T[(a.channel, e)]["ver"] == a.version]
        for e in on:
            if e not in envs:
                print("%s: at %s on %s, not %s, left alone" % (e, T[(a.channel, e)]["ver"], a.channel, a.version))
    else:
        envs = want_envs(a.envs, on)
        for e in envs:
            if (a.channel, e) not in T:
                raise Refuse("%s has no %s manifest" % (e, a.channel))
            if T[(a.channel, e)]["ver"] != a.version:
                raise Refuse("%s is at %s on %s, not %s" % (e, T[(a.channel, e)]["ver"], a.channel, a.version))
    if not envs:
        raise Refuse("no env is at %s on %s" % (a.version, a.channel))
    out = {}
    auto = a.envs.strip() in ("", "all")
    for e in envs:
        c = T[(a.channel, e)]
        m = dict(c, seq=now, kid=kid)
        if a.action == "days":
            if a.days is None:
                raise Refuse("days needs a number")
            m["days"] = a.days
        else:
            m["state"] = a.action
            if a.action == "live" and a.days is not None:   # restart the window
                m["days"], m["pub"] = a.days, now
            elif a.action == "live" and window_past(c, now):
                if a.channel == "stable":
                    raise Refuse("%s: pub + days is already past, live would open it to every board at once: "
                                 "give days (it restarts the window, 0 opens it to all)" % e)
                print("WARNING %s: pub + days is already past, the whole window is open (live with days restarts it)" % e)
            if m["state"] in ("pull", "recall"):
                a.new_recalled.add((e, c["ver"], c["sha"]))
                if not c["prev"]:
                    if not auto:
                        raise Refuse("%s has no prev to go back to" % e)
                    m["state"] = "pause"   # the firmware reads pull and recall with no prev as pause
                    print("%s: no prev to go back to, written as pause" % e)
        if all(m[k] == c[k] for k in ("state", "days", "pub", "kid")):
            print("%s: nothing to change on %s, skipped" % (e, a.channel))
        else:
            out[(a.channel, e)] = m
        # the same image on the other channel follows, or a recalled build stays live there
        oth = T.get((other(a.channel), e))
        if a.action != "days" and not a.this_only and oth and oth["sha"] == c["sha"]:
            ns = m["state"]
            if ns in ("pull", "recall") and not oth["prev"]:
                ns = "pause"
                print("%s: no prev on %s, written as pause there" % (e, other(a.channel)))
            if oth["state"] != ns:
                if ns == "live" and other(a.channel) == "stable" and window_past(oth, now):
                    raise Refuse("%s: the same image on stable follows and its pub + days is already past: "
                                 "live it on stable with days, or use this_channel_only" % e)
                out[(other(a.channel), e)] = dict(oth, seq=now, kid=kid, state=ns)
    if not out:
        raise Refuse("nothing changed")
    return out


def do_resign(a, T, now, kid):
    """After a key change: every manifest as it is, a new seq, the new key's kid and signature."""
    if a.envs.strip() not in ("", "all"):
        raise Refuse("resign signs every manifest, not named envs")
    if not any(m["kid"] != kid for m in T.values()):
        raise Refuse("every manifest is already on kid %d" % kid)
    return {k: dict(m, seq=now, kid=kid) for k, m in T.items() if m["kid"] != kid}


def reseq(out, T, now, kid):
    """One seq per board covers both channels, and one run signs everything with one seq: every manifest
    not in the plan is signed again as it is. A tree with two seqs is a rolled-back or edited one."""
    for k in T:
        if k not in out:
            out[k] = dict(T[k], seq=now, kid=kid, note="same seq")
    return out


def write_pair(tree, chan, env, text, sig):
    rel = mrel(chan, env)
    p = os.path.join(tree, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    for path, data in ((p + ".sig", sig), (p, text.encode("ascii"))):   # .sig first
        tmp = path + ".new"
        with open(tmp, "wb") as f:
            f.write(data)
        os.replace(tmp, path)


def run(a):
    tree = os.path.abspath(a.tree)
    tmp = tempfile.mkdtemp(prefix="otasign.", dir=a.tmp)
    try:
        pub = pub_of_key(a.key, tmp)
        kid, kpub = read_cert(os.path.join(tree, "m/key"), os.path.join(tree, "m/key.sig"), a.root, tmp, "m/key")
        if kpub != pub:
            raise Refuse("m/key kpub is not the public half of the signing key")
        pem = pem_of_pub(pub, tmp, "server")
        old = None
        if a.old_cert:
            okid, opub = read_cert(os.path.join(a.old_cert, "key"), os.path.join(a.old_cert, "key.sig"),
                                   a.root, tmp, "old key")
            if okid >= kid:
                raise Refuse("the old certificate (kid %d) is not below m/key (kid %d)" % (okid, kid))
            old = (okid, pem_of_pub(opub, tmp, "old"))
        elif a.action == "resign":
            raise Refuse("resign needs --old-cert, the m/key and m/key.sig from before the change")
        T = load_tree(tree, (kid, pem), old, tmp)
        now = int(a.now if a.now else time.time())
        seqs = {m["seq"] for m in T.values()}
        if len(seqs) > 1:
            low = sorted(k for k, m in T.items() if m["seq"] < max(seqs))[0]
            raise Refuse("the tree has more than one seq (%s is at %d, the top is %d): every run signs all "
                         "manifests with one seq, so this tree was rolled back or edited"
                         % (mrel(low[0], low[1]), T[low]["seq"], max(seqs)))
        pems = {kid: pem}
        if old:
            pems[old[0]] = old[1]
        idx = load_index(tree, T, pems, kid, tmp)
        if idx:
            seqs.add(idx["seq"])
        if len(seqs) > 1:
            raise Refuse("the tree has more than one seq (the manifests and m/index): every run signs all of them "
                         "with one seq, so this tree was rolled back or edited")
        top = max(seqs or [0])
        if now <= top:
            raise Refuse("the clock (%d) is not past the newest seq (%d)" % (now, top))
        a.recalled = idx["recalled"] if idx else set()
        a.new_recalled = set()
        live_check(a, T, idx, pems, kid, tmp)
        clock_check(a, now)
        plan = (do_publish if a.action == "publish" else do_resign if a.action == "resign" else do_state)(a, T, now, kid)
        plan = reseq(plan, T, now, kid)
        envs_after = {c: {e for (cc, e) in set(T) | set(plan) if cc == c} for c in ("stable", "preview")}
        itext = index_text(now, kid, envs_after, a.recalled | a.new_recalled)
        isig = sign(a.key, itext.encode("ascii"), CTX_IDX, tmp)
        if not verify(pem, itext.encode("ascii"), isig, CTX_IDX, tmp):
            raise Refuse("m/index: the new signature does not verify")
        done = []
        for (chan, env), m in sorted(plan.items()):
            text = manifest_text(env, chan, m)
            sig = sign(a.key, text.encode("ascii"), CTX_MAN, tmp)
            if not verify(pem, text.encode("ascii"), sig, CTX_MAN, tmp):
                raise Refuse("%s: the new signature does not verify" % env)
            done.append((chan, env, text, sig, m))
        for chan, env, text, sig, m in done:   # all signed and checked, now the tree
            write_pair(tree, chan, env, text, sig)
            if m.get("note") and a.action != "resign":
                continue   # unchanged content, only the seq: not listed
            print("%s %-8s %-24s %s state=%s days=%d sha=%s size=%d%s" % (
                a.action, chan, env, m["ver"], m["state"], m["days"], m["sha"][:12], m["size"],
                " (" + m["note"] + ")" if m.get("note") else ""))
        for path, data in (("m/index.sig", isig), ("m/index", itext.encode("ascii"))):   # .sig first
            with open(os.path.join(tree, path + ".new"), "wb") as f:
                f.write(data)
            os.replace(os.path.join(tree, path + ".new"), os.path.join(tree, path))
        real = [d for d in done if not d[4].get("note")] or done
        chans = sorted({c for c, _, _, _, _ in real})
        names = sorted({e for _, e, _, _, _ in real})
        msg = "ota: %s %s %s%s, %d manifests (%s)" % (
            a.action, a.version or "kid %d" % kid, "+".join(chans),
            " days=%d" % a.days if a.days is not None else "", len(real),
            ",".join(names) if len(names) <= 3 else "%d envs" % len(names))
        if a.msg_file:
            with open(a.msg_file, "w") as f:
                f.write(msg + "\n")
        print("%s (%d manifests signed in all, one seq)" % (msg, len(done)))
    finally:
        for n in os.listdir(tmp):
            os.remove(os.path.join(tmp, n))
        os.rmdir(tmp)


# ---- release listing (the workflow downloads what this names)

def list_assets(a):
    """The release JSON (a file, or stdin) plus any asset pages (GET /releases/<id>/assets?per_page=100&page=N)."""
    j = json.load(open(a.release)) if a.release else json.load(sys.stdin)
    ver_key(a.version)
    if j.get("tag_name") != "v" + a.version:
        raise Refuse("the release is %r, want v%s" % (j.get("tag_name"), a.version))
    if j.get("draft"):
        raise Refuse("the release is a draft")
    if bool(j.get("prerelease")) != ("-rc" in a.version):
        raise Refuse("prerelease flag and version disagree (RC = pre-release, final = release)")
    assets = list(j.get("assets", []))
    for pg in a.pages or []:
        assets += json.load(open(pg))
    rx = re.compile(r"([a-z0-9_]+)-firmware\.v%s\.bin" % re.escape(a.version))
    have = {}
    for x in assets:
        m = rx.fullmatch(x.get("name", ""))
        if m:
            have[m.group(1)] = (x["name"], int(x["size"]))
    if a.envs.strip() in ("", "all"):
        have = {e: v for e, v in have.items() if not NOT_OTA.search(e)}
        envs = sorted(have)
    else:
        envs = want_envs(a.envs, have)
    miss = [e for e in envs if e not in have]
    if miss or not envs:
        raise Refuse("no release asset for: %s" % (" ".join(miss) or "any env"))
    for e in envs:
        print("%s\t%d" % (have[e][0], have[e][1]))


def selftest(a):
    """The container's OpenSSL: version >= 3.5 and one SLH-DSA sign, verify, refuse."""
    tmp = tempfile.mkdtemp(prefix="otasign.", dir=a.tmp)
    try:
        v = ossl(["version"], tmp).decode().strip()
        m = re.match(r"OpenSSL (\d+)\.(\d+)", v)
        if not m or (int(m.group(1)), int(m.group(2))) < (3, 5):
            raise Refuse("OpenSSL >= 3.5 needed, got: " + v)
        k = os.path.join(tmp, "k.pem")
        ossl(["genpkey", "-algorithm", "SLH-DSA-SHA2-128s", "-out", k], tmp)
        pem = pem_of_pub(pub_of_key(k, tmp), tmp)
        s = sign(k, b"x\n", CTX_MAN, tmp)
        if not verify(pem, b"x\n", s, CTX_MAN, tmp) or verify(pem, b"y\n", s, CTX_MAN, tmp) \
                or verify(pem, b"x\n", s, CTX_KEY, tmp):
            raise Refuse("the sign and verify self test failed")
        print("openssl ok: " + v)
    finally:
        for n in os.listdir(tmp):
            os.remove(os.path.join(tmp, n))
        os.rmdir(tmp)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("action", choices=("publish", "days", "pause", "pull", "recall", "live", "resign", "assets", "selftest", "served-list"))
    p.add_argument("--tree")
    p.add_argument("--key", help="server key PEM, a file path")
    p.add_argument("--root-header", help="FwUpdate.h, holds the root public key")
    p.add_argument("--root-hex", help="the root public key, 64 hex (tests)")
    p.add_argument("--version", default="")
    p.add_argument("--channel", choices=("stable", "preview"), default="stable")
    p.add_argument("--envs", default="all")
    p.add_argument("--days", default=None)
    p.add_argument("--paused", action="store_true")
    p.add_argument("--this-channel-only", dest="this_only", action="store_true",
                   help="a state action leaves the same image on the other channel as it is")
    p.add_argument("--leave", default="", help="publish with envs all: tree envs left without a new bin")
    p.add_argument("--old-cert", help="dir with the key and key.sig from before a key change (resign)")
    p.add_argument("--served", help="dir the workflow filled from the live server (STATUS and m/...)")
    p.add_argument("--phase", choices=("index", "rest"), default="rest", help="served-list: the index files first")
    p.add_argument("--skip-live-check", dest="skip_live", action="store_true")
    p.add_argument("--release", help="assets: the release JSON file (else stdin)")
    p.add_argument("--pages", nargs="*", help="assets: more asset pages, JSON files")
    p.add_argument("--assets", help="dir with the release bins")
    p.add_argument("--tmp", default=None, type=os.path.abspath, help="scratch dir (inside the openssl container's mount)")
    p.add_argument("--now", default=None, help="signing time, epoch s (tests)")
    p.add_argument("--msg-file")
    a = p.parse_args()
    try:
        if a.days is not None:
            if a.days == "":
                a.days = None
            elif a.action not in ("publish", "days", "live"):
                raise Refuse("days is only for publish, days and live")
            elif not DEC_RE.fullmatch(a.days) or int(a.days) > DAYS_MAX:
                raise Refuse("days is 0 to %d" % DAYS_MAX)
            else:
                a.days = int(a.days)
        a.now = int(a.now) if a.now else None
        if a.action == "served-list":
            if a.version:
                ver_key(a.version)
            if a.phase == "index":
                print("\n".join(INDEX_PATHS))
            else:
                for p_ in served_paths(served_envs(os.path.abspath(a.tree), a.envs, a.assets, a.version, a.served)):
                    print(p_)
        elif a.action == "assets":
            list_assets(a)
        elif a.action == "selftest":
            selftest(a)
        else:
            if not (a.tree and a.key and (a.root_header or a.root_hex)) or (a.action != "resign" and not a.version):
                raise Refuse("needs --tree --key --version and --root-header or --root-hex")
            if a.action == "publish" and not a.assets:
                raise Refuse("publish needs --assets")
            if a.paused and a.action != "publish":
                raise Refuse("paused is only for publish")
            if a.leave and a.action != "publish":
                raise Refuse("leave is only for publish")
            if a.version:
                ver_key(a.version)
            a.key = os.path.abspath(a.key)
            a.root = bytes.fromhex(a.root_hex) if a.root_hex else root_from_header(a.root_header)
            if len(a.root) != PUB_LEN:
                raise Refuse("the root key is not 32 bytes")
            run(a)
    except (Refuse, OSError, ValueError) as e:
        print("REFUSED: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
