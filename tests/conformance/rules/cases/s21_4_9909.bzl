//! case: s21_4_9909
//! doc: spec
//! section: 21.4
//! title: an enum element into its underlying integer annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 10.2
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: Array<Color> yields Color; enum to underlying int is never implicit (§5.1)

public enum Color
  Red, Green;
end Color;
public class Program
  public static method Main()
    var a := new Array<Color>();
    a.Add(Color.Green);
    for var c: int in a do
      Console.WriteLine(c);
    end;
  end Main;
end Program;
