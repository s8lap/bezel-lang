//! case: s14_2_9802
//! doc: spec
//! section: 14.2
//! title: a class whose generic base in another module supplies an ordinary interface member conforms
//! rule: spec §14.2 (v0.361) rule 1: "Implementation may be direct (the class declares the matching members),
//!   inherited (a base class declares them), or compiler-generated (the implicit `Dispose`)" — and §14.1
//!   (v0.361): "A generic type is instantiated by being **named**, not only by being constructed", a base clause
//!   being one of the sites that forms an instantiation.
//! cites: 14.2, 14.1, 11.2, 12.1, 2.8.2
//! expect: run
//! output: int
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probes xmod_generic_base_ordinary_iface_lib/main).
//!   The ordinary-interface twin of the base-clause substitution s14_2_9801, across a module boundary.
module Conf;
import LibG;
// trace: LibG declares IFace, whose member is `method WriteInt(value: long);`, and GBase<T>, whose
// WriteInt(value: T) prints `int`. This file declares MySer: GBase<long>, IFace. §14.1 makes the base clause an
// instantiation site — "A generic type is instantiated by being **named**, not only by being constructed", and
// the list of sites names "in a base clause or interface list" — so the base MySer inherits from is GBase<long> and the member it inherits is GBase's
// WriteInt(value: long), spelled exactly as IFace's member requires. §14.2 rule 1 gives the conformance its form:
// "Implementation may be direct (the class declares the matching members), inherited (a base class declares them),
// or compiler-generated (the implicit `Dispose`)" — the inherited arm applies, so MySer conforms to the IFace it
// lists, across the module boundary (§2.8.2: "Cross-module use of a public generic is not restricted relative to
// same-module use"). The receiver is typed IFace, so the call reaches the receiver's own inherited WriteInt, which
// prints `int`, and the program then prints `done`. MEASURED on the staging tip (ea8020407) through the corpus
// runner, with the whole import chain presented: the program compiles, runs, and prints `int` / `done`. The mutant —
// the same program with the base clause naming `GBase<string>`, so the inherited member is WriteInt(value: string)
// and matches nothing — was measured to be refused at MySer's declaration, so the case discriminates on the
// compile rc.
public class MySer: GBase<long>, IFace
end MySer;
public class Program
  public static method Main(): int
    var s: IFace := new MySer();
    s.WriteInt(5);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
