//! case: s28_3_5_9826
//! doc: spec
//! section: 28.3.5
//! title: a static generic callee returning its bare type parameter yields a borrow of its
//!   source argument
//! rule: *Static callee:* as instance — an admissible static signature.
//! cites: 28.3.5, 28.8, 3.6
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Row 5,
//!   static callee (as instance): Pick<T>(a: T): T returns a borrow whose source is the
//!   plain parameter `a`, here the local `w`, which still owns the widget. Accepting twin:
//!   s28_3_5_9827.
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
    var w := new Widget(7);
    Console.WriteLine(w.N);
    Eater<Widget>.Take(Fn.Pick(w));
    return 0;
  end Main;
end Program;
