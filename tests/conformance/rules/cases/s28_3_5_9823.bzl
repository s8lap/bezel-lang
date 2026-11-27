//! case: s28_3_5_9823
//! doc: spec
//! section: 28.3.5
//! title: an `owned T` return at a class substitution feeds an `owned` parameter
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.8, 3.6
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Accepting
//!   twin of s28_3_5_9822: Id(owned x: T): owned T is row 1 (the marker claims the row), a
//!   fresh owned production. Trace: the box still holds Widget(7), printed before Take.
module Conf;
import System;

public interface IThing
  method Val(): int;
end IThing;

public class Widget: IThing
  public N: int;

  public constructor(n: int)
    this.N := n;
  end constructor;

  public method Val(): int => this.N;
end Widget;

public class BoxC<T> where T: class
  private owned v: T;

  public constructor(owned v: T)
    this.v := v;
  end constructor;

  public method Get(): T => v;

  public method Id(owned x: T): owned T => x;
end BoxC;

public class Eater<T>
  public static method Take(owned x: T)
  end Take;
end Eater;

public class Fn
  public static method Pick<T>(a: T): T => a;

  public static method Mk<T>(owned a: T): owned T where T: class => a;
end Fn;

public class Program
  public static method Main(): int
    using var b := new BoxC<Widget>(new Widget(7));
    Console.WriteLine(b.Get().N);
    Eater<Widget>.Take(b.Id(new Widget(8)));
    return 0;
  end Main;
end Program;
