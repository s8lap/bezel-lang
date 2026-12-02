//! case: s7_4_9990
//! doc: spec
//! section: 7.4
//! title: a narrowing killed by a nullable reassignment leaves a case arm nullable
//! rule: the variable is reassigned from a nullable-typed expression
//! cites: 7.4, 19
//! expect: reject
//! diagnostic: reassigned
//! issue: 6698
//! notes: Harvested from the rev-m73 (#6698) review (probe c04_case_arm_narrowing_invalidated_reject). Spec-decided from 20 and 7.4 v0.361. Written with a nullable call (Source) rather than the probe's bare null, so the invalidating form is unambiguous.
module Conf;
// trace: n is narrowed by the null test, then n := Source() reassigns it from an int? expression, which invalidates the narrowing; the case arm n is int? again, the case is int?, and the const int cannot take it.
public class Program
  public static method Source(): int?
    return 5;
  end Source;

  public static method Main()
    var n: int? := 3;
    if n <> null then
      n := Source();
      const t: int := (case 1 of 1 => n, _ => 7);
      Console.WriteLine(t);
    end;
  end Main;
end Program;
