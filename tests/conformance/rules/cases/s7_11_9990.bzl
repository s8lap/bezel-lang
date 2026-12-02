//! case: s7_11_9990
//! doc: spec
//! section: 7.11
//! title: a parameter narrowed by an enclosing null test is a non-nullable if-expression branch
//! rule: The rule reads the operand's **static** type, so an operand that [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is a non-nullable operand
//! cites: 7.11, 7.4, 20
//! expect: run
//! stdout: 4
//! issue: 6698
//! notes: Harvested from the rev-m73 (#6698) review (probe c03_if_narrowed_param_accept). Spec-decided from 20 and 7.4 v0.361. Rejecting twin: s20_9991 (the same expression with no null test).
module Conf;
// trace: F(4): q = 4 is non-null, so q is narrowed to int inside the test; the branches are int and int, the expression is int and is returned by the int method; it selects q = 4. Prints 4.
public class Program
  public static method F(q: int?): int
    if q <> null then
      return (if true then q else 7);
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine(F(4));
  end Main;
end Program;
