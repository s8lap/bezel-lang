//! case: s14_2_9950
//! doc: spec
//! section: 14.2
//! title: a nullable type argument at a method-level type parameter naming a class bound is refused
//! rule: `C<W?>` fails `notnull`, `class`, `value` and every type bound
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10081
//! notes: Harvested by R44 h09 from the m54b review probe; verdict traced from the cited sentence.
module Conf;
// trace: C<T> where T: Base is a type bound naming a class; it implies non-null T. `C<B?>?` supplies the nullable argument B?, which fails every type bound.

public class Base()
end Base;
public class C<T> where T: Base
end C;
public class W
  public method M<B>(c: C<B?>?) where B: Base
  end M;
end W;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
