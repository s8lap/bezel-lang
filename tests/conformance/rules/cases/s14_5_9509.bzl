//! case: s14_5_9509
//! doc: spec
//! section: 14.5
//! title: a target-bound parameter checked against an argument-bound sibling:
//!   conforming
//! rule: A type parameter still unbound is bound from the call's **target
//!   type**, where the call site has one
//! cites: 14.5, 14.2
//! expect: run
//! stdout: True
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_09) review
//!   (corpus-candidates).
module Conf;
// trace: A = IAnimal from the argument, B = Dog from the target Dog?; Dog implements IAnimal, so `where B: A`
//   holds on the full substitution. Up returns null: r = null prints True.

public interface IAnimal end IAnimal;
public class Dog: IAnimal public constructor() end constructor; end Dog;
public static class Q
  public static method Up<A, B>(a: A): owned B? where B: A
    return null;
  end Up;
end Q;

public class Program
  public static method Main()
    var a: IAnimal := new Dog();
    var r: Dog? := Q.Up(a);
    Console.WriteLine(r = null);
  end Main;
end Program;
