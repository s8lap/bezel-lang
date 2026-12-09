//! case: s2_8_3_7451
//! doc: spec
//! section: 2.8.3
//! title: values of two same-named types from two modules keep their own identity when used without naming
//! rule: A type is identified program-wide by its declaring module name, its qualified type name
//! cites: 2.2, 2.8.3
//! expect: run
//! output: 103 5 103 5
//! issue: 10463
//! notes: the two Box types differ by module AND by arity; multi-module (LibA, LibB, Mid, then the case). Spec-decided by 2.2 and 2.8.3 rule 3; the issue's own single-module twin repro is not buildable on this tree, so this is the cross-module shape of #10463. Harvested from the rev-m34 review (useonly)
module App;
import Mid;
public class Q
  public static method Main(): int
    using var a := Mid.P.MakeA(3);
    using var b := Mid.P.MakeB(4);
    Console.WriteLine($"{a.Val()} {b.Val()} {Mid.P.TakeA(a)} {Mid.P.TakeB(b)}");
    return 0;
  end Main;
end Q;
