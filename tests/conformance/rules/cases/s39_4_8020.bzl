//! case: s39_4_8020
//! doc: spec
//! section: 39.4
//! title: a query over a fresh user collection may not leave the body
//! rule: A result that holds a collection or an object, directly or through a query, may not
//!   leave the body where its elements are of a class or interface type that is not
//!   runtime-managed
//! cites: 39.4, 41.1
//! expect: reject
//! diagnostic: query
//! issue: 11624
module Conf;

public class Grid: ICollectionLiteralTarget<Grid, Array<int>>, IEnumerable<Array<int>>
  private owned _rows: Array<Array<int>>;

  public constructor()
    _rows := [[1, 2], [3]];
  end constructor;

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<Array<int>>): owned Grid => new Grid();

  public method GetEnumerator(): owned IEnumerator<Array<int>> => _rows.GetEnumerator();
end Grid;

public class Program
  static method Long(): IEnumerable<Array<int>> => new Grid().Where(lambda(r) => r.Count > 1);

  public static method Main()
    using var q := Long();
    for var r in q do
      Console.WriteLine(r.Count);
    end for;
  end Main;
end Program;
