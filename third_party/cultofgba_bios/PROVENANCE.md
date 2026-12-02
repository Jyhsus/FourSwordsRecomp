# Replacement GBA BIOS (third party)

* Source: <https://github.com/Cult-of-GBA/BIOS>, commit
  `61158c3ca38e5742425c65ae3d7080c02f59df57`, copied 30 Nov 2026.
* Licence: MIT, `LICENSE` in this folder (DenSinH and fleroviux).
* `bios.bin` is the upstream prebuilt image, 16,384 bytes, SHA-1
  `756f7e25a6204d224b3cd5212f4db60c85d05889`. It was **not** rebuilt here (no ARM
  assembler on the development machine), so that it matches the sources is read
  from the upstream history (the image changes with its last source commits), not
  verified.
* Left out of the copy: `screenshot.png` and upstream's `.gitignore`.
* Added here: this file and `recompile.toml`.

It is not Nintendo's BIOS. Upstream states that high accuracy is not its goal and
that sound calls are not all implemented. How the project uses it: DESIGN section
8.2.
