//! case: s39_2_7990
//! doc: spec
//! section: 39.2
//! title: a dispatched generic method may not read a `T` borrow after the transfer of its source
//! rule: The body of a dispatched generic method is rejected unless its constraints exclude every type at which it fails
//! cites: 39.2, 14.2
//! expect: reject
//! diagnostic: live
//! issue: 11645
module Conf;

public class Cup<T>
  public V: T;

  public constructor(v: T)
    V := v;
  end constructor;
end Cup;

public class Base
  public virtual method Go<T>(owned c: Cup<T>)
    var v := c.V;
    Program.Eat<T>(move c);
    Program.Show<T>(v);
  end Go;
end Base;

public class Program
  public static method Eat<T>(owned c: Cup<T>)
    c.Dispose();
  end Eat;

  public static method Show<T>(v: T)
    Console.WriteLine("shown");
  end Show;

  public static method Main()
    using var b := new Base();
    b.Go<int>(new Cup<int>(3));
  end Main;
end Program;
