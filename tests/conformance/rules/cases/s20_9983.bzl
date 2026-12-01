//! case: s20_9983
//! doc: spec
//! section: 20
//! title: an if expression over two sibling generic classes is rejected even with a Base<int> annotation
//! rule: If neither converts into the other, the expression is a compile error directing to an explicit conversion or upcast — there is no sibling-class least-upper-bound search
//! cites: 20, 5.1, 12.9
//! expect: reject
//! diagnostic: no common type
//! issue: 9996
//! notes: Harvested from the #9996 review (rev-m27, probe r1_sibling_annot; written fresh from 20). Sub<int> and Sib<int> are siblings under Base<int>: neither converts into the other, and 20 states there is no sibling-class least-upper-bound search. The written Base<int> on the local does not type the branches (20: no branch-level target-typing beyond the bare-null rule). Both constructed values are classes of the same generic base, as the issue says. See #10044 for the open sibling run shape. Accepting twin: s20_9985 (Sub into its base class Base). One error ground: the join.
module Conf;
// trace: Sub<int> does not convert to Sib<int> or the reverse (siblings), so the if expression has no common type; the annotation does not change the branch types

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
      var v: Base<int> := (if k = 0 then new Sub<int>(1) else new Sib<int>(2));
      Console.WriteLine(v.V.ToString());
      _ := v;
    end for;
  end Main;
end Program;
