//! case: s39_4_0003
//! doc: spec
//! section: 39.4
//! title: an iterator frame holds the local that its function argument captures
//! rule: a plain function-typed argument contributes its source set to the frame's
//! cites: 39.4, 39.2
//! expect: reject
//! diagnostic: borrow
//! issue: 5698
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Each(read: () -> string): IEnumerable<string>
    yield return read();
  end Each;

  public static method Keep(owned x: Item) => Console.WriteLine(x.Name);

  public static method Main()
    var item := new Item("a");
    var frame := Each(lambda() => item.Name);
    Keep(move item);
    for var s in frame do
      Console.WriteLine(s);
    end;
  end Main;
end Program;
