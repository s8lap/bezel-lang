//! case: s28_3_9996
//! doc: spec
//! section: 28.3
//! title: a closure over a generic iterator's plain Array parameter may not be stored into a field
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3, 29.3
//! expect: reject
//! diagnostic: field
//! notes: Harvested from the #10176 review (rev-m108). The lambda captures the plain parameter `xs` (its source set is the caller's array), and
//!     the store into the field `h.F` is an announcement-erasing position. The single ground is that store.
module Conf;

public class H
  public F: (() -> int)? := null;
end H;

public class Program
  public static method Gen<T>(xs: Array<T>, h: H): IEnumerable<T>
    h.F := lambda() => xs.Count;
    yield return xs[0];
  end Gen;

  public static method Main()
    var h := new H();
    var js: Array<int> := [7, 8];
    for var w in Gen<int>(js, h) do
      Console.WriteLine(w);
    end for;
  end Main;
end Program;
