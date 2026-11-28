//! case: s9_7_9908
//! doc: spec
//! section: 9.7
//! title: a generic class storing RG<T> built from its parameter into a field keeps the string at T = string
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 28.9, 14.1
//! expect: run
//! output: 4
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g10_generic_class_field_store).
//!   RG<T> at T = string has a string field after substitution; the last call passes "p199" (4
//!   characters) and the stored record is a value copy, so the program prints 4.
//!   Hold<string>.Set stores the record into the instance property G.
module Conf;

public record RG<T>(v: T, k: int);

public class Hold<T>
  public property G: RG<T>? := null;
  public constructor() end constructor;
  public method Set(v: T)
    G := new RG<T>(v, 2);
  end Set;
end Hold;

public class Program
  public static readonly H: Hold<string> := new Hold<string>();

  public static method Main(): int
    var i := 0;
    while i < 200 do
      H.Set("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(H.G!.v.Length);
    return 0;
  end Main;
end Program;
