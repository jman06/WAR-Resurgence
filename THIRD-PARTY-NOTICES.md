# Third-party notices

Generic DCS/ADSP and Voodoo code derive from BSD-3-Clause MAME components;
retain their source headers and full notices in licenses/. The CarnEvil port
also has an MIT notice (sp00nz). MidwayRecomp derives from MIT N64Recomp
(Wiseguy); Rabbitizer, ELFIO, fmt and toml++ retain their individual notices.
The translator's GCC/libstdc++ support carries applicable runtime exception
terms, and Winpthreads retains its combined notices. These terms do not license
original WAR game code or media. The project's own contribution license still
needs selection before publication. No public release is authorized by this
staging operation. Third-party binaries are supplied only as a local candidate
pending final artifact-specific distribution review.

## Windows portable preview 821

The optional Windows ZIP contains unmodified tool binaries in a separate
runtime directory. The tools build local code on the player's machine. No
original arcade files are included. The source checkout uses installed tools.

- CPython 3.13.18 with Tk 8.6.15, build 20261201. See
  [python-build-standalone](https://github.com/astral-sh/python-build-standalone/releases/tag/20261201),
  [CPython](https://github.com/python/cpython/tree/v3.13.18),
  'runtime/python/LICENSE.txt' and the license files under 'runtime/python/tcl'.
- NumPy 2.5.5, CFFI 2.1.1, pycparser 3.12, typing_extensions 4.16.0 and SoundFile
  0.14.0. Their wheel metadata and license files are under
  'runtime/python/Lib/site-packages'. See the included 'licensing/license_notes.md',
  '_soundfile_data/COPYING' and [libsndfile 1.2.2 sources](https://github.com/libsndfile/libsndfile/releases/tag/1.2.2).
- MSYS2 UCRT64 GCC 16.2.0 revision 7, binutils 2.47 and MinGW-w64 15.
  [GCC source package including MSYS2 patches](https://repo.msys2.org/mingw/sources/mingw-w64-gcc-16.2.0-7.src.tar.zst).
  The [MSYS2 source archive](https://repo.msys2.org/mingw/sources/) provides
  the other source packages. Look for the mingw-w64 packages for binutils 2.47,
  GCC libraries, headers, CRT, winpthreads, GMP 6.3.0, ISL 0.28, MPC 1.4.1,
  MPFR 4.2.2, gettext, libiconv, zlib 1.4 and zstd 1.6.0. See the
  [build recipes](https://github.com/msys2/MINGW-packages) and the notices in
  'runtime/ucrt64/share/licenses', 'runtime/ucrt64/share/doc' and 'licenses'.
  GCC itself is covered by the GPL. The runtime exception applies only to
  the components identified in the corresponding license notices.

This is a private review candidate. Before public distribution, verify the
exact corresponding source archives for every shipped component, retain
access to them and finish the publication checklist.
