//! case: s2_8_2_8451
//! doc: spec
//! section: 2.8.2
//! title: a method of an imported generic class that calls a sibling type is callable at string and int
//! rule: Cross-module use of a public generic is not restricted relative to same-module use.
//! cites: 2.8.3
//! expect: run
//! output: 42 42 2
//! issue: 10498
//! notes: Harvested from the r45-c-10498 control. Multi-module: lib.bzl declares G<T> whose method bodies call the sibling Helper, main.bzl uses it at string and int. No argument has the instantiation's own representation, so the spec asks for acceptance. The refusing shape (an argument typed by the type parameter into an unreconstructed body) is not harvested because spec 2.8.2 lets an implementation decline it with a diagnostic.
module A;
import L;
// trace: gs.Run() = Helper.Bump(41) = 42; gi.Run() = 42; gi.Take(7) = Helper.Bump(1) = 2. Interpolation holes are separated by single spaces: 42 42 2.
public class M
  public static method Main(): int
    using var gs := new G<string>();
    using var gi := new G<int>();
    Console.WriteLine($"{gs.Run()} {gi.Run()} {gi.Take(7)}");
    return 0;
  end Main;
end M;
