//! case: s27_3_9851
//! doc: spec
//! section: 27.3
//! title: a lambda body converts to the target return slot at a typed local and at a nested lambda
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1
//! expect: run
//! output: 16
//!   v=3
//!   3
//! issue: 10094
//! notes: Harvested by R44 h09 from the m62a review probe; verdict traced from the cited sentence.
module Conf;
// trace: f: int body 5 widens to long. g: nested bodies, 7 widens to long at the innermost slot. h: a Sq record converts to IShape (5.1); Area() = 2 * 2 = 4. Sum 5 + 7 + 4 = 16. s: the innermost body is the string "v=3" at string. dd: the innermost body n (int 3) widens to long: 3. Output 16, v=3, 3.

public interface IShape
  method Area(): int;
end IShape;
public record Sq(S: int): IShape
  public method Area(): int => S * S;
end Sq;
public class Program
  public static method Main()
    var sq := new Sq(2);
    var f: () -> long := lambda() => 5;
    var g: () -> () -> long := lambda() => lambda() => 7;
    var h: () -> IShape := lambda() => sq;
    var n: int := 3;
    var s: () -> () -> string := lambda() => lambda() => $"v={n}";
    var dd: () -> () -> () -> long := lambda() => lambda() => lambda() => n;
    Console.WriteLine(f() + g()() + h().Area());
    Console.WriteLine(s()());
    Console.WriteLine(dd()()());
  end Main;
end Program;
