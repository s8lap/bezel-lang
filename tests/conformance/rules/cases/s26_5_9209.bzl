//! case: s26_5_9209
//! doc: spec
//! section: 26.5
//! title: a static auto-property is written, incremented and passed by ref through its type name
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 23.1, 22.3
//! expect: run
//! output: 6
//!   11
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe ok_static; loop removed). Trace: Count =
//!   3, +=1 gives 4, ++ gives 5, Bump(ref) gives 6, -- gives 5, ++ gives 6, so the first line is 6; then
//!   := 10 and += 1 give 11. Static members are admitted through the type name.
module Conf;

public class Box
  public property Size: int;
  public static property Count: int;
  public static method Bump(ref x: int)
    x := x + 1;
  end Bump;
end Box;

public class Program
  public static method Main()
    Box.Count := 3;
    Box.Count += 1;
    Box.Count++;
    Box.Bump(ref Box.Count);
    Box.Count--;
    Box.Count++;
    Console.WriteLine(Box.Count);
    Box.Count := 10;
    Box.Count += 1;
    Console.WriteLine(Box.Count);
  end Main;
end Program;
