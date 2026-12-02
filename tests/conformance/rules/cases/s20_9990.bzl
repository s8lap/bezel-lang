//! case: s20_9990
//! doc: spec
//! section: 20
//! title: a bare null branch makes the if expression nullable, so an int store is rejected
//! rule: it target-types to the **nullable form** of the other branches' common type
//! cites: 20, 7.4
//! expect: reject
//! diagnostic: nullable
//! issue: 6698
//! notes: Harvested from the rev-m73 (#6698) review (probe c01_if_null_branch_nullable_reject). Spec-decided from 20 and 7.4 v0.361.
module Conf;
// trace: k is narrowed non-null by its non-null initializer (7.4), so the other branch's type is int; the null branch target-types to int?, the expression is int?, and a const of type int cannot take it.
public class Program
  public static method Main()
    var k: int? := 5;
    const j: int := (if true then k else null);
    Console.WriteLine(j);
  end Main;
end Program;
