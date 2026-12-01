//! case: s20_9986
//! doc: spec
//! section: 20
//! title: an if expression over two instantiations of one generic class is rejected
//! rule: If neither converts into the other, the expression is a compile error directing to an explicit conversion or upcast — there is no sibling-class least-upper-bound search
//! cites: 20, 5.1, 12.9
//! expect: reject
//! diagnostic: no common type
//! issue: 9996
//! notes: Harvested from the #9996 review (rev-m27, probe r3_diff_args; written fresh from 20 and 12.9). 12.9: classes and concrete generic types are always invariant, so Sub<int> and Sub<string> are unrelated types and neither converts into the other; 20 then makes the join a compile error. See #10044 for the sibling run shape. Accepting twin: s20_9985.
module Conf;
// trace: Sub<int> and Sub<string> are distinct constructed types with no conversion either way, so the if expression has no common type

public class Base<T>
  public V: T;
  public constructor(v: T)
    V := v;
  end constructor;
end Base;

public class Sub<T>: Base<T>
  public constructor(v: T)
    base(v);
  end constructor;
end Sub;

public class Sib<T>: Base<T>
  public constructor(v: T)
    base(v);
  end constructor;
end Sib;

public class Program
  public static method Main()
    for var k in 0 ..< 2 do
      var v := (if k = 0 then new Sub<int>(1) else new Sub<string>("s"));
      _ := v;
    end for;
  end Main;
end Program;
