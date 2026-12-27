//! case: s39_4_0002
//! doc: spec
//! section: 39.4
//! title: an iterator call over a fresh object is admitted when the same expression consumes it
//! rule: An unbound owned temporary that is the receiver of such a call and is not taken over
//!   (*Queries over a fresh value*, below), or is passed to it as a plain argument … is
//!   admissible only when the returned frame is itself fully consumed within the same full
//!   expression
//! cites: 39.4, 37.6
//! expect: run
//! output: 1
//!  end
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Letters(r: Item): IEnumerable<string>
    yield return r.Name;
  end Letters;

  public static method Main()
    Console.WriteLine(Letters(new Item("n")).Count());
    Console.WriteLine("end");
  end Main;
end Program;
