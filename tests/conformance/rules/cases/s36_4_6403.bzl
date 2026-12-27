//! case: s36_4_6403
//! doc: spec
//! section: 36.4
//! title: a fluent builder call over a named builder may not be yielded from an owning iterator
//! rule: Any call — instance, static, or extension method, or a function-value invocation
//! cites: 29.2, 36.4, 36.5
//! expect: reject
//! diagnostic: borrow
module Conf;
import System.Collections.Generic;
import System.Text;

public class Program
  static method Pages(text: StringBuilder): IOwningEnumerable<StringBuilder>
    yield return text.Append("x");
  end Pages;

  public static method Main()
    using var text := new StringBuilder();
    for var page in Pages(text) do Console.WriteLine(page.Length); end;
  end Main;
end Program;
