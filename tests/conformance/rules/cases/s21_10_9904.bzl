//! case: s21_10_9904
//! doc: spec
//! section: 21.10
//! title: a local record as the whole body of a case arm is admitted
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is: method, constructor, destructor,
//!   and accessor bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//!   statement-position arm bodies.
//! cites: 21.10, 19.2
//! expect: run
//! output: 7
//! issue: 10121
//! notes: Harvested from rev-m87 (#10121) (h14). 
module Conf;
// trace: Case-statement arm bodies are statement-position (A.7: Statement is valid in a CaseStmt) and admit a LocalTypeDecl; the wildcard arm matches, F returns 7, Main prints 7.

public class Program
  private static method F(): int
    var x := 1;
    case x of
      _ => record R(y: int);
    end case;
    return 7;
  end F;

  public static method Main()
    Console.WriteLine($"{F()}");
  end Main;
end Program;
