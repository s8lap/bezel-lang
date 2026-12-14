//! case: s14_2_9803
//! doc: spec
//! section: 14.2
//! title: a local class inheriting an imported class's ISerializer conformance is reached through it
//! rule: spec §14.2 (v0.361) rule 1: "Implementation may be direct (the class declares the matching members),
//!   inherited (a base class declares them), or compiler-generated (the implicit `Dispose`)".
//! cites: 14.2, 11.2, 2.14, 2.8.2
//! expect: run
//! output: str:ab
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probes xmod_subclass_of_imported_impl_lib/main).
//!   The imported base's conformance reaches the local subclass, and the surface reaches the receiver through it.
module Conf;
import LibI;
// trace: LibI declares ISer, which lists ISerializer and declares all thirteen members of stdlib §2.14's surface,
// so ISer conforms to ISerializer (§14.2 rule 1, the direct arm: "Implementation may be direct (the class declares
// the matching members)"). This file declares Sub: ISer — the subclass does NOT list ISerializer again, and does
// not need to: the implementation of the surface is inherited, and §14.2 rule 1's inherited arm is "a base class
// declares them". §14.2 reads what a class LISTS, so Sub lists no interface of its own — but Sub is a class
// derived from a class that conforms to ISerializer, and the conformance it inherits is the one the receiver's
// static type needs. The receiver here is typed ISerializer, and the call `s.WriteString("ab")` reaches the
// receiver's own inherited WriteString, which prints `str:ab`; the program then prints `done`. The base crosses the
// module boundary unchanged (§2.8.2: no restrictions beyond visibility). MEASURED on the staging tip (ea8020407)
// through the corpus runner, with the whole import chain presented: the program compiles, runs, and prints
// `str:ab` / `done`. The mutant — the same program with the imported class's WriteString printing `imported`
// instead of `str:ab` — was measured to print `imported` / `done`, so the case discriminates on the printed stdout:
// the call reaches the IMPORTED base's member, two declarations away from the receiver's static type.
public class Sub: ISer
end Sub;
public class Program
  public static method Main(): int
    var s: ISerializer := new Sub();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
