//! case: s41_1_8002
//! doc: spec
//! section: 41.1
//! title: an array of a type parameter is read at its interface instantiation
//! rule: A type that names a type parameter is read at each instantiation
//! cites: 41.1, 3.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public interface IShape
  method Area(): int;
end IShape;

public class Square: IShape
  private _side: int;

  public constructor(side: int)
    _side := side;
  end constructor;

  public method Area(): int => _side * _side;
end Square;

public class Program
  static method Listed<T>(x: T): owned Array<T>
    var r := new Array<T>();
    r.Add(x);
    return r;
  end Listed;

  public static method Main()
    using var s := new Square(2);
    using var a := Listed<IShape>(s).ToArray();
    Console.WriteLine(a.Count);
  end Main;
end Program;
