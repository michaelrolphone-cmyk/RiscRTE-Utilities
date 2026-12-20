"""Materialize the labeled-capture controller without changing frozen RF profiles."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

APPS = Path(__file__).resolve().parents[1] / 'Apps'
PATCH = APPS / 'shared_sdr/labeled-identity.patch'
# Pin both ends so a later controller change cannot silently rebase the guard.
DIGESTS = {
    'context_fingerprint_app.inc': (
        '757ac801d2c2ae66f2f45b9810aec8f52c8f155811d37966bd077c1a7b47b3f1',
        '121cba39757d88e595ecf745ec7342f634eaa1a689df7541592f7fb51826d030'),
    'context_signal_library.inc': (
        'd7b7b04b5175231f036f17bf12594a91348230b1fdefbb8a841fea38ffac20ef',
        'c2acedd77de00e4d2e4099545c58b13ac0b1122ecd2b0c18c1e48cec634f244d'),
    'rf_application.inc': (
        '4f526341e4b2cac1859916a8d1dd7cc4f1527118bc6de809e90ed193421b5b2a',
        '8233b810eaf3b63bb9ed0539b74c9f214802873922957bbd29bc713292ddcead'),
    'rf_controls.inc': (
        '14500565170cbf2c94301adbb1be502e137982f10904236025851c5cef1a677a',
        'af19ebbf71d8e685c26095eba9c12f6b927f3c337e10a58a3081851ca12a3d6d'),
    'rf_signature_app.inc': (
        'b93b923619f61c706d369179b33bcdb1a9d60f1501bb5384ae2ff3096e1a388f',
        '5400965e593850e3f43638cdde1b768f38c5149e0d06c84f71f15acd5af032fc'),
    'rf_temporal_app.inc': (
        '5defa2ffe945e920dec26fa2e6d100379c4886d8376675333c7b06926fb76f0c',
        '2161e85d461068b3fd528d65c810c167ca2050fb91a1e5a3be57c1b1353c2180'),
}


def check(path, expected):
    if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        raise ValueError(f"RF source mismatch for {path.name}. Review the labeled-capture changes before updating digests.")


def stage(include):
    with tempfile.TemporaryDirectory(prefix="labeled-capture-") as work:
        work = Path(work)
        for name, (original, _) in DIGESTS.items():
            shutil.copyfile(APPS / name, work / name)
            check(work / name, original)
        subprocess.run(['git', 'apply', '--no-index', '-p2', str(PATCH)], cwd=work, check=True)
        output = include / 'rf_identity'
        output.mkdir(exist_ok=True)
        for name, (_, expected) in DIGESTS.items():
            check(work / name, expected)
            shutil.copyfile(work / name, output / name)
