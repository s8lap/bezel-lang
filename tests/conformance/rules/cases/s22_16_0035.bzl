//! case: s22_16_0035
//! doc: spec
//! section: 22.16
//! title: with two contract roots the effective requires is the disjunction
//!   of the roots' clauses
//! rule: effective `requires` = the **disjunction over roots** of each
//!   root's clause conjunction ... `requires` evaluation short-circuits at
//!   the first satisfied root; if none is satisfied the violation names
//!   every root's failed clause set.
//! cites: 22.16
//! expect: run
//! stdout: 104
module Conf;

public interface IPos
  method Take(x: int): int
    requires(x > 0);
end IPos;

public interface INeg
  method Take(v: int): int
    requires(v < 0);
end INeg;

public class C : IPos, INeg
  public method Take(n: int): int
    return n;
  end Take;
end C;

public class Program
  public static method Main()
    var p: IPos := new C();
    var q: INeg := new C();
    var n := 0;
    try _ := p.Take(5); n := n + 1; catch ContractViolationException => n := n + 100; end;
    try _ := p.Take(-5); n := n + 1; catch ContractViolationException => n := n + 100; end;
    try _ := q.Take(-5); n := n + 1; catch ContractViolationException => n := n + 100; end;
    try _ := q.Take(5); n := n + 1; catch ContractViolationException => n := n + 100; end;
    try _ := p.Take(0); n := n + 1; catch ContractViolationException => n := n + 100; end;
    Console.WriteLine(n);
  end Main;
end Program;
