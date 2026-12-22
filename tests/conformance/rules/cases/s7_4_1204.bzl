//! case: s7_4_1204
//! doc: spec
//! section: 7.4
//! title: a yield return ends the narrowing of a mutably captured local
//! rule: the block performs any operation that can transfer control to user code: ... a `yield return` (the consumer runs at the suspension)
//! cites: 7.4, 29.2
//! expect: reject
//! diagnostic: narrow
//! issue: 7433
module Conf;

public class Program
  static method Gen(ev: EventSource<int>): IEnumerable<int>
    var x: string? := "abc";
    using var sub := ev.Subscribe(lambda(v: int) => do x := null; end);
    if x <> null then
      yield return 1;
      yield return x.Length;
    end if;
  end Gen;

  public static method Main()
    using var ev := new EventSource<int>();
    for var i in Gen(ev) do
      Console.WriteLine(i);
      ev.Raise(0);
    end for;
  end Main;
end Program;
