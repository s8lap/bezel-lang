//! case: s27_6_9978
//! doc: spec
//! section: 27.6
//! title: a compound subtraction through the type path DateTime.Year is rejected
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 26.5, stdlib 2.5
//! expect: reject
//! diagnostic: no static
//! notes: Moved from the #9811 gtest suite (fix-forward 1 of r43-c271-9811). DateTime.Year is an
//!   instance property (stdlib 2.5: public readonly property Year: int). Through the type name it
//!   can only be the 27.6 formation of the getter, which has no setter reference, so `-=` is refused.
//!   Green on staging; the first #9811 commit admitted it and dropped the write.
module Conf;

public class Program
  public static method Main(): int
    var d := new DateTime(2024, 1, 2);
    DateTime.Year -= 1;
    Console.WriteLine(d.Year);
    return 0;
  end Main;
end Program;
