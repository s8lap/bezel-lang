//! case: s4_1_9900
//! doc: spec
//! section: 4.1
//! title: a catch arm whose when guard is a class value is rejected
//! rule: Conditions of `if`/`elif` and `while`, and a `case`/`catch` arm's `when` guard ([§19.4](#sec-guards)), require `bool`.
//! cites: 4.1, 19.4, 21.2
//! expect: reject
//! diagnostic: guard condition must be `bool`
//! issue: 10043
//! notes: Harvested from the #10043 review (rev-c25, probe p_catch; written fresh from 4.1). The guard of a catch arm requires bool (4.1 names the catch arm), and the guard here is a Box. One error ground. Accepting twin: s4_1_9905 (guards that are bool by form).
module Conf;
// trace: the guard `b` is a Box, not a bool, so the catch arm is rejected at the guard

public class Box
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    try
      throw new IOException("io");
    catch
      IOException when b => Console.WriteLine("a"),
      Exception => Console.WriteLine("none")
    end try;
  end Main;
end Program;
