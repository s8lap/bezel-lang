//! case: s39_4_0001
//! doc: spec
//! section: 39.4
//! title: a loop over an iterator call whose plain argument is a fresh object is rejected
//! rule: An unbound owned temporary that is the receiver of such a call and is not taken over
//!   (*Queries over a fresh value*, below), or is passed to it as a plain argument … is
//!   admissible only when the returned frame is itself fully consumed within the same full
//!   expression
//! cites: 39.4, 37.6
//! expect: reject
//! diagnostic: temporary
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Letters(r: Item): IEnumerable<string>
    yield return r.Name;
  end Letters;

  public static method Main()
    for var s in Letters(new Item("f")) do
      Console.WriteLine(s);
    end;
  end Main;
end Program;
