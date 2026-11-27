//! case: s12_2_9752
//! doc: spec
//! section: 12.2
//! title: a derived class in another module may add a differently named member (accepting twin)
//! rule: Declaring a member in a derived class with the same name as any inherited member visible
//!   at the derived class's declaration site is a compile error
//! cites: 12.2, 12.1
//! expect: run
//! stdout: 5
module App;
import LibH;

public class Sub: KRo
  public method Take(a: Tag): Tag => a;
end Sub;

public class Program
  public static method Main()
    var s := new Sub();
    var t := new Tag("abc");
    Console.WriteLine(s.Take(t).n.Length + s.Keep(t).n.Length);
  end Main;
end Program;
