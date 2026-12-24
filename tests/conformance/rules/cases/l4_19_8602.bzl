//! case: l4_19_8602
//! doc: stdlib
//! section: 4.19
//! title: an extension block over a generic parameter forms an eligible FrozenArray at the receiver
//! rule: `T` is restricted by the compiler to sendable value types and
//!   `string` (a compiler-intrinsic restriction in the `Atomic<T>` style, checked at
//!   instantiation per language spec §3.6) … Each member of a generic
//!   extension block is read, for §3.6 rule 2, §14.1 and §14.2, as a generic
//!   method that declares the block's parameters before its own — bound by
//!   the receiver at a call or a property read (§26.5 step 2)
//! cites: 4.19, 26.4, 3.6
//! expect: run
//! output: 2
//! notes: r49-m30-10892 corpus-candidates/v14_extension_generic_with_int.bzl.
//!   The block's parameter is bound by the receiver to `int` at the call, where
//!   §3.6 rule 2 evaluates the element's sendability.
module M;
import System;
import System.Collections;
extension Array<T>
  method Fz(): owned FrozenArray<T>
    return FrozenArray<T>.From(this);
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
