//! case: s22_6_9939
//! doc: spec
//! section: 22.6
//! title: a record that lists IEnumerable<Point> reaches an IEnumerable<Point> parameter
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit
//!   conversions (§5.1) and the `ref`/`out` modifiers
//! cites: 22.6, 5.1, 14.2, 9.6
//! expect: run
//! output: 2
//! issue: 10798
//! notes: Harvested from rev-m108. Accepting twin of s22_6_9934: PointBox lists IEnumerable<Point> and
//!   declares GetEnumerator (§14.2 rule 2); the record is boxed at the call (§5.1).
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public record Point
  public X: int;
  public Y: int;
  public constructor(x: int, y: int) X := x; Y := y; end constructor;
end Point;

public record PointBox: IEnumerable<Point>
  public method GetEnumerator(): owned IEnumerator<Point>
    return new Array<Point>(0).GetEnumerator();
  end GetEnumerator;
end PointBox;

// Two overloads: only the generic one can take the first argument, so the second
// argument alone decides whether any candidate applies (§22.6 stage 3).
public static class Q
  public static method F(xs: Array<string>, p: IEnumerable<Point>): int
    return 1;
  end F;
  public static method F<T>(xs: Array<T>, p: IEnumerable<Point>): int
    return 2;
  end F;
end Q;

public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var v: PointBox := new PointBox();
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
