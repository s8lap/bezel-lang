//! case: s39_2_6403
//! doc: spec
//! section: 39.2
//! title: a holder that is set anew before each inner loop does not keep the collection that the
//!   next round replaces
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 41.1
//! expect: run
//! output: 6
//!   3
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;
public class Pages
  public static method Load(page: int): owned OwningArray<R>
    var items := new OwningArray<R>();
    for var i in 0..<3 do items.Add(new R(page * 10 + i)); end;
    return items;
  end Load;
end Pages;

public class Program
  public static method Main()
    var gaps := 0;
    var page := Pages.Load(1);
    for var next in 2..4 do
      var previous: R? := null;
      for var item in page do
        if previous is not null then gaps := gaps + item.N - previous!.N; end;
        previous := item;
      end;
      page := Pages.Load(next);
    end;
    Console.WriteLine(gaps);
    Console.WriteLine(page.Count);
  end Main;
end Program;
