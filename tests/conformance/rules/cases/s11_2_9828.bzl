//! case: s11_2_9828
//! doc: spec
//! section: 11.2
//! title: 200 dispatches through a widened generic-interface slot each receive the caller's value
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 12.1
//! expect: run
//! output: 200
//! issue: 10815
//! notes: Harvested from rev-m123 (the #10815 review). The implementing class is generic, so the
//!   interface slot is reached through the itable; §11.2 rule 1 admits the widening and §12 dispatch
//!   must hand the implementation the caller's value, not a reinterpretation of its bytes. Trace: the
//!   loop calls q.M(i * 5) for i in 0..199; each call returns the decimal text of its own argument, so
//!   the match counter reaches 200.
module Conf;

public interface I<T>
  method M(x: T): string;
end I;

public class E<U>: I<int>
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "null"; end if;
    return x!.ToString();
  end M;
end E;

public class Program
  public static method Main()
    var ok := 0;
    var q: I<int> := new E<string>();
    var i := 0;
    while i < 200 do
      if q.M(i * 5) = (i * 5).ToString() then ok := ok + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok.ToString());
  end Main;
end Program;
