//! case: s20_9984
//! doc: spec
//! section: 20
//! title: an if expression over two sibling generic classes is rejected with no annotation
//! rule: If neither converts into the other, the expression is a compile error directing to an explicit conversion or upcast — there is no sibling-class least-upper-bound search
//! cites: 20, 5.1, 12.9
//! expect: reject
//! diagnostic: no common type
//! issue: 9996
//! notes: Harvested from the #9996 review (rev-m27, probe r1 without its annotation; written fresh from 20). The unannotated spelling of s20_9983: the join of Sub<int> and Sib<int> is the whole error. The expression is a compile error, not the first branch class. See #10044 for the open sibling run shape. Accepting twin: s20_9985.
module Conf;
// trace: the same siblings with no written type: neither branch type converts into the other, so there is no common type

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
      var v := (if k = 0 then new Sub<int>(1) else new Sib<int>(2));
      Console.WriteLine(v.V.ToString());
      _ := v;
    end for;
  end Main;
end Program;
