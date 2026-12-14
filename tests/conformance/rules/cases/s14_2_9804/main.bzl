//! case: s14_2_9804
//! doc: spec
//! section: 14.2
//! title: an ISerializer conformance inherited through two module boundaries is reached through it
//! rule: spec §14.2 (v0.361) rule 1: "Implementation may be direct (the class declares the matching members),
//!   inherited (a base class declares them), or compiler-generated (the implicit `Dispose`)" — and §2.8.3 (v0.361)
//!   rule 1: "The build supplies the transitive closure."
//! cites: 14.2, 11.2, 2.14, 2.8.3, 2.8.2
//! expect: run
//! output: str:ab
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probes xmod_transitive_lib2/lib1/main). The
//!   two-level import: the surface reaches the class through two module boundaries, so the whole chain must be
//!   presented — §2.8.3 rule 1: "A build must present the artifacts of the root compilation's direct imports and,
//!   transitively, of every module those artifacts' interfaces reference".
module Conf;
import LibA;
// trace: LibB declares BBase, which declares all thirteen members of stdlib §2.14's surface; LibA declares
// ABase: BBase; this file declares MySer: ABase, ISerializer. §14.2 rule 1 gives the conformance its form:
// "Implementation may be direct (the class declares the matching members), inherited (a base class declares them),
// or compiler-generated (the implicit `Dispose`)" — the inherited arm applies, and the class that declares the
// members is two levels up the inheritance chain. The chain crosses two module boundaries, so the build must
// present the transitive closure: §2.8.3 rule 1, "A build must present the artifacts of the root compilation's
// direct imports and, transitively, of every module those artifacts' interfaces reference" — which is why this
// case's dependency files are ordered `a_base.bzl` (LibB), then `b_mid.bzl` (LibA), then `main.bzl`. The receiver
// here is typed ISerializer, and the call `s.WriteString("ab")` reaches the receiver's own inherited WriteString,
// which prints `str:ab`; the program then prints `done`. MEASURED on the staging tip (ea8020407) through the corpus
// runner, with the whole import chain presented: the program compiles, runs, and prints `str:ab` / `done`. The
// mutant — the same program with the deepest class's (BBase's) WriteString printing `deep` instead of `str:ab` —
// was measured to print `deep` / `done`, so the case discriminates on the printed stdout: the call reaches the
// member declared TWO module boundaries away.
public class MySer: ABase, ISerializer
end MySer;
public class Program
  public static method Main(): int
    var s: ISerializer := new MySer();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
