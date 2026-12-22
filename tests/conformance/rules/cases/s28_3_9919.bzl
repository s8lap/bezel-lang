//! case: s28_3_9919
//! doc: spec
//! section: 28.3
//! title: the Value of an iterated dictionary entry is a borrow and is rejected at an owned parameter
//! rule: Field access `obj.f` where `f` is not `owned` | Borrowed (source: `obj`)
//! cites: 28.3, 28.8
//! expect: reject
//! diagnostic: borrow
//! issue: 11058
module Conf;

public class I: IDisposable
  public N: int := 7;
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Program
  public static method Eat(owned i: I)
    Console.WriteLine("eat");
  end Eat;
  public static method Main(): int
    using var kept := new I();
    using var d := new Dictionary<string, I>();
    d.Add("a", kept);
    for var kv in d do
      Eat(kv.Value);
    end for;
    return 0;
  end Main;
end Program;
