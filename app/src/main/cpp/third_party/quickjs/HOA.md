# QuickJS in HOA

This directory contains the unmodified embeddable engine sources from
[QuickJS 2026-06-04](https://bellard.org/quickjs/quickjs-2026-06-04.tar.xz)
under the MIT license in `LICENSE`.

Archive SHA-256: `b376e839b322978313d929fd20663b11ba58b75df5a46c126dd19ea2fa70ad2a`.

HOA compiles these sources directly into `libjsvm.so` with hidden engine
symbols. The command-line interpreter, module loader, and compiler executables
are excluded from the Android build.
