//! case: l4_19_8603
//! doc: stdlib
//! section: 4.19
//! title: an extension block over a generic class forms an eligible FrozenArray at the receiver
//! rule: `T` is restricted by the compiler to sendable value types and
//!   `string` (a compiler-intrinsic restriction in the `Atomic<T>` style, checked at
//!   instantiation per language spec §3.6) … Each member of a generic
//!   extension block is read, for §3.6 rule 2, §14.1 and §14.2, as a generic
//!   method that declares the block's parameters before its own — bound by
//!   the receiver at a call or a property read (§26.5 step 2)
//! cites: 4.19, 26.4, 3.6
//! expect: run
//! output: 0
//! notes: r49-m30-10892 corpus-candidates/v30_extension_on_generic_class_int.bzl.
//!   The block's parameter is the generic class's own, bound by the receiver to
//!   `int` at the call.
module M;
import System;
import System.Collections;
public class Box<T>
  public constructor() end constructor;
  public property V: T? := null;
end Box;
extension Box<T>
  method Fz(): owned FrozenArray<T>
    var acc: Array<T> := [];
    return FrozenArray<T>.From(acc);
  end Fz;
end;
public class Program
  public static method Main(): int
    using var b := new Box<int>();
    using var z := b.Fz();
    Console.WriteLine(z.Length);
    return 0;
  end Main;
end Program;
