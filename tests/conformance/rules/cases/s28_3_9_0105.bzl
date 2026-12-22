//! case: s28_3_9_0105
//! doc: spec
//! section: 28.3.9
//! title: a borrow a method returned from inside the moved value is frozen
//! rule: A borrow that a call, an accessor or an indexer returns ... is inside each source it has by the rules above
//! cites: 28.3.9, 28.3.1, 28.8.1, 30.14
//! expect: reject
//! diagnostic: `b`
//! issue: 7434
module Conf;

public sealed class Q
  public N: int := 1;
end Q;

public sealed class R
  public owned f: Q? := new Q();
  public property F: Q => f!;
  public method Take(): owned Q? => move f;
end R;

public sealed class Page
  private owned _q: Q := new Q();
  public method First(): Q => _q;
end Page;

public sealed class Doc
  public owned page: Page? := new Page();
end Doc;

public class Program
  static method W(owned p: Page?)
    p?.Dispose();
  end W;

  public static method Main()
    using var doc := new Doc();
    var b := doc.page!.First();
    var c := move doc.page;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
