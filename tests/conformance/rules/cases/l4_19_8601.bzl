//! case: l4_19_8601
//! doc: stdlib
//! section: 4.19
//! title: an extension block over a concrete int element forms an eligible FrozenArray
//! rule: `T` is restricted by the compiler to sendable value types and
//!   `string` (a compiler-intrinsic restriction in the `Atomic<T>` style, checked at
//!   instantiation per language spec §3.6) … Each member of a generic
//!   extension block is read, for §3.6 rule 2, §14.1 and §14.2, as a generic
//!   method that declares the block's parameters before its own — bound by
//!   the receiver at a call or a property read (§26.5 step 2)
//! cites: 4.19, 26.4, 3.6
//! expect: run
//! output: 2
//! notes: r49-m30-10892 corpus-candidates/v13_extension_concrete_int.bzl. The
//!   extension block's parameter is bound by the receiver to `int`, a sendable
//!   value type, so the `FrozenArray<int>` it forms has an eligible element.
module M;
import System;
import System.Collections;
extension Array<int>
  method Fz(): owned FrozenArray<int>
    return FrozenArray<int>.From(this);
  end Fz;
end;
public class Program
  public static method Main(): int
    using var a: Array<int> := [1, 2];
    using var z := a.Fz();
    Console.WriteLine(z.Length);
    return 0;
  end Main;
end Program;
