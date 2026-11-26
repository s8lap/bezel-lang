//! case: s2_3_9910
//! doc: spec
//! section: 2.3
//! title: a user class declaring writable Length, Path, CanRead, Start, Source
//!   and Buffer stays writable
//! rule: every other always-available name may be shadowed by local
//!   declarations under the normal
//! cites: 2.3, 23.3
//! expect: run
//! output: 5
//!   z
//!   True
//!   5
//!   q
//!   9
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   a02_user_stream_subclass). A user type's members are its own declarations,
//!   so the stdlib read-only rule does not reach them. Trace: Length is set to 4
//!   and incremented to 5; Path is z; CanRead is True; Start is 2 + 3 = 5; Source
//!   is q; Buffer is 9.
module Conf;

import System;

public class Counting
  private _n: int := 0;

  public property Length: int
    get => _n;
    set => _n := value;
  end Length;

  public property Path: string := "a";
  public property CanRead: bool := false;
  public property Start: int := 0;
  public property Source: string := "s";
  public property Buffer: int := 0;
end Counting;

public class Program
  public static method Main(): int
    var c := new Counting();
    c.Length := 4;
    c.Length++;
    c.Path := "z";
    c.CanRead := true;
    c.Start := 2;
    c.Start += 3;
    c.Source := "q";
    c.Buffer := 9;
    Console.WriteLine(c.Length);
    Console.WriteLine(c.Path);
    Console.WriteLine(c.CanRead);
    Console.WriteLine(c.Start);
    Console.WriteLine(c.Source);
    Console.WriteLine(c.Buffer);
    return 0;
  end Main;
end Program;
