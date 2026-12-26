//! case: s39_2_6410
//! doc: spec
//! section: 39.2
//! title: a method that is given the loop variable does not keep the collection that the next
//!   round replaces
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 29.2
//! expect: run
//! output: 1
//!   2
//!   12
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;
public class Printer
  public method Show(item: R) Console.WriteLine(item.N); end Show;
end Printer;

public class Program
  static method Load(page: int): owned OwningArray<R>
    var items := new OwningArray<R>();
    items.Add(new R(page));
    return items;
  end Load;

  public static method Main()
    using var printer := new Printer();
    var page := Program.Load(1);
    for var k in 2..3 do
      for var item in page do printer.Show(item); end;
      page := Program.Load((if k = 3 then 12 else k));
    end;
    for var item in page do printer.Show(item); end;
  end Main;
end Program;
