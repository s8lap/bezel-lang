//! case: s2_7_9733
//! doc: spec
//! section: 2.7
//! title: the own module's name qualifies a case pattern, a lambda parameter, an is test and a catch type
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7, 19.3
//! expect: run
//! output: g
//!   True
//!   p
//!   3
//! notes: Harvested from rev-m93-ff1 (admit_own_module_qualifier_every_type_position; #10625 and #10626
//!   shapes excluded). Expression-side half. The source looped 150 times; one pass is kept.
module ModX;
// trace: Pick(Green): the second arm `ModX.Color.Green =>` matches, printing g. f tests `Blue = c` for c = Blue: True. `new ModX.P(1, 2)` boxed to Object tests `is ModX.P`: p. The thrown ModX.MyErr("xyz") is caught by the typed arm `var e: ModX.MyErr`, and `e.Message.Length` is 3. Each `ModX.X` is the own-module qualifier (rule 2).
public enum Color Red, Green, Blue; end Color;
public record P(X: int, Y: int);
public class MyErr: Exception
  public constructor(m: string) base(m); end constructor;
end MyErr;
public class Program
  public static method Pick(c: ModX.Color)
    case c of
      ModX.Color.Red => Console.WriteLine("r"),
      ModX.Color.Green => Console.WriteLine("g"),
      _ => Console.WriteLine("o")
    end case;
  end Pick;
  public static method Main(): int
    Pick(ModX.Color.Green);
    var f := lambda(c: ModX.Color) => ModX.Color.Blue = c;
    Console.WriteLine(f(ModX.Color.Blue));
    var o: Object := new ModX.P(1, 2);
    if o is ModX.P then Console.WriteLine("p"); end if;
    try
      throw new ModX.MyErr("xyz");
    catch
      var e: ModX.MyErr => Console.WriteLine(e.Message.Length.ToString());
    end;
    return 0;
  end Main;
end Program;
