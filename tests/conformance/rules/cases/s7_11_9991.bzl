//! case: s7_11_9991
//! doc: spec
//! section: 7.11
//! title: a local narrowed by its non-null initializer is an int branch that widens against a long branch
//! rule: The rule reads the operand's **static** type, so an operand that [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is a non-nullable operand
//! cites: 7.11, 7.4, 20
//! expect: run
//! stdout: 5
//! issue: 6698
//! notes: Harvested from the rev-m73 (#6698) review (probe c06_if_narrowed_widen_accept). Spec-decided from 20 and 7.4 v0.361. k is narrowed by the declaration's non-null initializer (7.4's assignment form); were it not, int? and long would have no common type.
module Conf;
// trace: k := 5 narrows k to non-null (7.4), so the true branch is int; the other is long; int widens into long, the expression is long and takes k = 5. Prints 5.
public class Program
  public static method Main()
    var k: int? := 5;
    const j: long := (if true then k else 7L);
    Console.WriteLine(j);
  end Main;
end Program;
