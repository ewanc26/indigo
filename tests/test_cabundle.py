#!/usr/bin/env python3
"""Host checks for romfs/cacert.pem and tools/make_cabundle.py (needs openssl)."""
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "tools" / "make_cabundle.py"
BUNDLE = ROOT / "romfs" / "cacert.pem"
BLOCK = re.compile(r"# ([^\n]+)\n# SHA-256 [0-9a-f]{64}\n(-----BEGIN CERTIFICATE-----\n"
                   r".*?-----END CERTIFICATE-----\n)", re.S)
# Each operator needs a root that still works once P-256 CA keys are distrusted.
OPERATORS = ("ISRG", "DigiCert", "GTS", "Amazon", "USERTrust", "GlobalSign")

checks = failures = 0


def check(ok, what):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print(f"FAIL cabundle: {what}", file=sys.stderr)


def build(source, out):
    return subprocess.run([sys.executable, str(SCRIPT), str(source), str(out)],
                          capture_output=True, text=True)


def strong(pem):
    """True for an RSA key of 3072 bits or more, or a P-384 key."""
    text = subprocess.run(["openssl", "x509", "-noout", "-text"], input=pem,
                          capture_output=True, text=True, check=True).stdout
    bits = int(re.search(r"Public-Key: \((\d+) bit", text).group(1))
    return "secp384r1" in text if "id-ecPublicKey" in text else bits >= 3072


committed = BUNDLE.read_text(encoding="utf-8")
blocks = BLOCK.findall(committed)
check(len(blocks) == committed.count("BEGIN CERTIFICATE"), "a root has no name and fingerprint")

with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    out = tmp / "out.pem"

    # Rebuilding from the committed file gives it back byte for byte, so its
    # names, fingerprints and order match the script's list.
    check(build(BUNDLE, out).returncode == 0, "rebuilding from the committed bundle fails")
    check(out.exists() and out.read_text(encoding="utf-8") == committed,
          "committed bundle differs from what the script writes")

    # A source that has lost a wanted root must not replace the bundle.
    short = tmp / "short.pem"
    short.write_text(committed.replace(blocks[0][1], ""), encoding="utf-8")
    out.write_text("previous bundle\n", encoding="utf-8")
    result = build(short, out)
    check(result.returncode != 0 and blocks[0][0] in result.stderr,
          "a missing root is not an error that names it")
    check(out.read_text(encoding="utf-8") == "previous bundle\n",
          "a missing root still overwrites the bundle")

check(all(name.startswith(OPERATORS) for name, _ in blocks),
      "a root belongs to an operator that OPERATORS does not list")

for operator in OPERATORS:
    check(any(strong(pem) for name, pem in blocks if name.startswith(operator)),
          f"{operator} has no P-384 or RSA 3072+ root")

print(f"cabundle: {checks} checks, {failures} failures")
sys.exit(1 if failures else 0)
