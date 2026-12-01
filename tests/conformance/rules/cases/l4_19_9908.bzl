//! case: l4_19_9908
//! doc: stdlib
//! section: 4.19
//! title: a generic holder of FrozenArray<T> instantiated at int is admitted
//! rule: `T` is restricted by the compiler to **sendable value types and `string`**
//! cites: 4.19, 3.6, 14.1
//! expect: run
//! output: 3
//! issue: 9238
//! notes: Accepting twin of the previous case: the same holder at the sendable value type int.
module Conf;

public class Holder<T>
  public owned items: FrozenArray<T>;
  public constructor(a: Array<T>)
    items := FrozenArray<T>.From(a);
  end constructor;
end Holder;

public class Program
  public static method Main()
    using var a: Array<int> := [1, 2, 3];
    using var h := new Holder<int>(a);
    Console.WriteLine(h.items.Length);
  end Main;
end Program;
