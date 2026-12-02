//! case: s14_2_9951
//! doc: spec
//! section: 14.2
//! title: a nullable type argument in a method return type naming an interface bound is refused
//! rule: `C<W?>` fails `notnull`, `class`, `value` and every type bound
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10081
//! notes: Harvested by R44 h09 from the m54c review probe; verdict traced from the cited sentence.
module Conf;
// trace: The return type `C<B?>?` names C at the nullable argument B?, which fails C's type bound where T: IFoo, exactly as at a parameter position.

public interface IFoo
  method F(): int;
end IFoo;
public class Impl(): IFoo
  public method F(): int => 1;
end Impl;
public class C<T> where T: IFoo
end C;
public class W
  public method M<B>(): C<B?>? where B: IFoo => null;
end W;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
