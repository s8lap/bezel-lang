//! case: s14_2_9949
//! doc: spec
//! section: 14.2
//! title: a nullable type argument at a method-level type parameter naming an interface bound is refused
//! rule: `C<W?>` fails `notnull`, `class`, `value` and every type bound
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10081
//! notes: Harvested by R44 h09 from the m54a review probe; verdict traced from the cited sentence.
module Conf;
// trace: `C<B?>?` names C at the nullable argument B?. C's bound where T: IFoo is a type bound, and a type bound implies non-null T; a nullable argument fails every type bound, whatever B binds to (B's own bound IFoo does not change that). The refusal is at the declaration; the method is never called here.

public interface IFoo
  method F(): int;
end IFoo;
public class Impl(): IFoo
  public method F(): int => 1;
end Impl;
public class C<T> where T: IFoo
end C;
public class W
  public method M<B>(c: C<B?>?) where B: IFoo
  end M;
end W;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
