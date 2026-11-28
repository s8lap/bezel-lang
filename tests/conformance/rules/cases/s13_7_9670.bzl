//! case: s13_7_9670
//! doc: spec
//! section: 13.7
//! title: a protected override of a protected abstract method is accepted and dispatches
//! rule: An override must declare the same visibility as the base member.
//! cites: 13.7, 12.1, 11.2
//! expect: run
//! stdout: 4
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe c_abstract). Over-reach control for the
//!   public-witness rule: it governs interface members only (11.2), and no interface is involved here. A
//!   declares a protected abstract Foo and D overrides it at the same visibility (protected), which 13.7
//!   requires, so the program is legal. A.Twice, a member of the declaring class, calls the protected Foo
//!   (13.1: the declaring class sees it); D's override answers 2, doubled to 4.
module Conf;

public abstract class A
  protected abstract method Foo(): int;
  public method Twice(): int => Foo() * 2;
end A;

public class D: A
  protected override method Foo(): int => 2;
end D;

public class Program
  public static method Main()
    var d := new D();
    Console.WriteLine(d.Twice());
  end Main;
end Program;
