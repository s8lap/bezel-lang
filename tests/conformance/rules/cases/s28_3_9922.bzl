//! case: s28_3_9922
//! doc: spec
//! section: 28.3
//! title: discarded record constructions sharing a live local's record or string leave that local
//!   intact, 200x
//! rule: is reclaimed automatically once the expression that produced it is finished with it
//! cites: 28.3.11, 21.9
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9517 review (r43-rev-m213-9517, probe c_nested_shared). Each iteration
//!   discards constructions that embed a live local record (inner) and a live local string (str)
//!   alongside fresh nested records. Only the unnamed temporaries are reclaimed; the locals keep their
//!   own references, so both remain 5 characters long at the end of every iteration: the bad counter
//!   stays 0.
module Conf;

public record Inner(s: string, n: int);
public record Outer(a: Inner, n: int);

public class Program
  public static method Main()
    var i := 0;
    var bad := 0;
    while i < 200 do
      var inner := new Inner("p" + (i + 1000).ToString(), 1);
      new Outer(inner, 30);
      _ := new Outer(inner, 31);
      var str := "q" + (i + 1000).ToString();
      new Inner(str, 2);
      new Outer(new Inner(str, 3), 4);
      _ := new Outer(new Inner(str, 3), 4);
      if inner.s.Length <> 5 then bad := bad + 1; end if;
      if str.Length <> 5 then bad := bad + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(bad);
  end Main;
end Program;
