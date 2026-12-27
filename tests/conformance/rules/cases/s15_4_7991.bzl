//! case: s15_4_7991
//! doc: spec
//! section: 15.4
//! title: AddRange from a constructor call of a user collection class is rejected
//! rule: A constructor of a user's collection class may store a literal, so its call counts as
//!   any other call does.
//! cites: 41.1, 15.4, 15.4.1
//! expect: reject
//! diagnostic: temporary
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
  public static method Main()
    using var ws := new Array<Array<int>>();
    ws.AddRange(new Grid());
    Console.WriteLine(ws.Count);
  end Main;
end Program;
