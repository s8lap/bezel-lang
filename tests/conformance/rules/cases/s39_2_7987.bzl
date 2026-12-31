//! case: s39_2_7987
//! doc: spec
//! section: 39.2
//! title: a record formed over `T` is judged at each instantiation, here at `int`
//! rule: and for a value type formed over one (`Box<T>` over `record Box<T>(V: T)`)
//! cites: 39.2, 3.6, 9.7
//! expect: run
//! output: 2
//! issue: 11645
module Conf;

public record Box<T>(V: T);

public class Cup<T>
  public B: Box<T>;

  public constructor(b: Box<T>)
    B := b;
  end constructor;
end Cup;

public class Program
  static method Eat<T>(owned c: Cup<T>): int => 1;

  static method Go<T>(owned c: Cup<T>)
    var b := c.B;
    var n := Eat<T>(move c);
    Console.WriteLine(Show<T>(b) + n);
  end Go;

  static method Show<T>(b: Box<T>): int => 1;

  public static method Main()
    Go<int>(new Cup<int>(new Box<int>(3)));
  end Main;
end Program;
