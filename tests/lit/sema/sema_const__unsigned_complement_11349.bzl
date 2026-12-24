// fix #11349 (§6.5 / §4.2, v0.376): the complement of an UNSIGNED constant
// is taken at the operand's own width.
//
// §6.5: "`~x` is the bitwise complement; for signed types, `~x = -(x + 1)`"
// — and for an unsigned operand the complement is the one within its width,
// so `~0u` is 4294967295 (the `uint` complement) and `~Z` over a `byte` is
// 255. §4.2 fixes the widths: `byte` 8, `ushort` 16, `uint` 32.
//
// The fold that produced -1 was `sema::foldIntConst` — an AST-only folder
// with no way to know the operand's type.
//
// Clean-compile ACCEPT: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
import System;
public class K
  public const A: uint := ~0u;
  public const Z: byte := 0;
  public const B: byte := ~Z;
  public const Y: ushort := 0;
  public const C: ushort := ~Y;
end K;

// NODIAG-NOT: error
// NODIAG-NOT: §
