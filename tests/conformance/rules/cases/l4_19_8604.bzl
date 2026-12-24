//! case: l4_19_8604
//! doc: stdlib
//! section: 4.19
//! title: an extension block over a class element forms an ineligible FrozenArray
//! rule: `T` is restricted by the compiler to sendable value types and
//!   `string` (a compiler-intrinsic restriction in the `Atomic<T>` style,
//!   checked at instantiation per language spec §3.6) … Each member of a
//!   generic extension block is read, for §3.6 rule 2, §14.1 and §14.2, as a
//!   generic method that declares the block's parameters before its own —
//!   bound by the receiver at a call or a property read (§26.5 step 2)
//! cites: 4.19, 26.4, 3.6
//! expect: reject
//! diagnostic: sendable
//! issue: 10893
//! notes: r49-m30-10892, the must-still-refuse arm of the extension-block
//!   shape: the block's parameter is bound by the receiver to the class
//!   `Canine`, which is not a sendable value type, so the `FrozenArray<Canine>`
//!   the block forms is ineligible. The compiler admits this one today
//!   (#10893): the element check does not reach an extension block's parameter.
module M;
import System;
import System.Collections;
public class Canine
  public constructor() end constructor;
end Canine;
extension Array<T>
  method Fz(): owned FrozenArray<T>
    return FrozenArray<T>.From(this);
  end Fz;
end;
public class Program
  public static method Main(): int
    var a: Array<Canine> := [new Canine()];
    using var z := a.Fz();
    Console.WriteLine(z.Length);
    return 0;
  end Main;
end Program;
