//! case: s14_5_9508
//! doc: spec
//! section: 14.5
//! title: a target-bound parameter checked against an argument-bound sibling:
//!   violating
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_08) review
//!   (corpus-candidates).
module Conf;
// trace: A is bound to IAnimal by the argument a, and B is bound to Rock by the target Rock?. The constraint
//   `where B: A` on the full substitution requires Rock to conform to IAnimal, which it does not: rejected at
//   the call.

public interface IAnimal end IAnimal;
public class Dog: IAnimal public constructor() end constructor; end Dog;
public class Rock public constructor() end constructor; end Rock;
public static class Q
  public static method Up<A, B>(a: A): owned B? where B: A
    return null;
  end Up;
end Q;

public class Program
  public static method Main()
    var a: IAnimal := new Dog();
    var r: Rock? := Q.Up(a);
    Console.WriteLine(r = null);
  end Main;
end Program;
