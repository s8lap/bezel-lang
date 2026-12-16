//! case: s2_7_6108
//! doc: spec
//! section: 2.7
//! title: a pattern head whose prefix matches no import is an error at that segment
//! rule: A prefix matching *no* import is an error at `A`
//! cites: 2.7, 19.3
//! expect: reject
//! diagnostic: unresolved identifier
//! notes: Pins #10668; admitting twin: the real-qualified-type-head case.
module Q;
public enum Color Red, Green; end Color;
public class Program
  public static method Main()
    var c := Color.Green;
    var n := 0;
    case c of
      Zzz.Color.Red => n := 1,
      Color.Green => n := 2
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
