# SDL2 for Wii U

`build.sh` downloads the SDL 2.32.10 release tarball
(sha256 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165),
applies `0001-wiiu-port.patch` (the Wii U backend) and
`0002-wiistation.patch` (GX2 interop, texture colour buffer, window texture
in MEM1, ProcUI throttle), and installs the result in `prefix/`.

Licence: zlib.
