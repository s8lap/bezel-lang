//! case: l7_4_9500
//! doc: stdlib
//! section: 7.4
//! title: Read and ReadLine through a TextReader-typed local reach the subclass override at every depth
//! rule: User code may derive from `TextReader`
//! cites: 7.4, 12.4, 14
//! expect: run
//! output: 1
//!   5
//!   1
//!   A-line
//!   A-line
//! notes: Harvested from the #9806 review (r43-rev-c273-9806, probe p1, with the generic-subclass, imported-
//!   subclass and ReadToEnd lines left out: those are open gaps, #9857). Virtual dispatch through the
//!   TextReader static type reaches the dynamic class: A.Read is 1, G overrides it to 5, H inherits A's
//!   1; ReadLine is A's override for both G and H. A compiler that reads stdin instead prints -1 and
//!   NULL.
module Conf;
import System.IO;

public class A: TextReader
  public override method Read(): int
    return 1;
  end Read;
  public override method ReadLine(): string?
    return "A-line";
  end ReadLine;
end A;

public class G: A
  public override method Read(): int
    return 5;
  end Read;
end G;

public class H: A
end H;

public class Program
  public static method Main(): int
    using var a0 := new A();
    using var g0 := new G();
    using var h0 := new H();
    var a: TextReader := a0;
    var g: TextReader := g0;
    var h: TextReader := h0;
    Console.WriteLine(a.Read().ToString());
    Console.WriteLine(g.Read().ToString());
    Console.WriteLine(h.Read().ToString());
    Console.WriteLine(g.ReadLine() ?? "NULL");
    Console.WriteLine(h.ReadLine() ?? "NULL");
    return 0;
  end Main;
end Program;
