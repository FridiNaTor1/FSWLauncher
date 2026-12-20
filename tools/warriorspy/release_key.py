# SPDX-License-Identifier: MIT
"""The public keys whose Ed25519 signatures updater.py accepts on a server release (release.py signs with the
private half, which lives only in the GitHub secret WARRIORSPY_SIGNING_KEY and on the owner's machine). Several
keys allow a rotation: ship a release (signed with the old key) that lists the new key, then sign with the new
one. An empty list: the server installs no release by itself (DEPLOY.md, Self-update)."""
PUBLIC_KEYS = (
    'b1287dab3498dc331726c9369b50c94ea05e1b34e7a85f4c004d8aff4ab5c61e',  # 2026-12-17, first release key
)
