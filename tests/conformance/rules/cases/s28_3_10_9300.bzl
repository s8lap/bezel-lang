//! case: s28_3_10_9300
//! doc: spec
//! section: 28.3.10
//! title: an owned user-source parameter is disposed on unwind when the callee throws before storing it
//! rule: Undischarged `owned` parameters' implicit disposals are established at entry to the body
//! cites: 28.8, 29.11
//! expect: run
//! output: 200
//!   200
//! notes: Harvested from the #9850 review (r43-rev-c277-9850, probe a03_throw_before_store). TSource is a user
//!   IEnumerable<int> class; Cnt.D counts its destructor runs. SetOrThrow(owned v, k) throws before the
//!   store (k = i >= 0 always), so v is still an undischarged owned parameter when the exception leaves
//!   the body: its disposal is established at entry and runs on the unwind (28.3.10). The caller catches
//!   the exception; each iteration disposes exactly one source: D = 200. Go returns 1 each: total 200.
//!   The #9850 defect was a caller-side free of a user IEnumerable class the callee had taken ownership
//!   of, a use-after-free; this case pins the ownership flow around it through stdout counters.
module Conf;

public class Cnt
  public static D: int := 0;
end Cnt;

public class TEnum: IEnumerator<int>
  private _i: int := 0;

  public constructor() end constructor;

  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;

  public property Current: int => _i;
end TEnum;

public class TSource: IEnumerable<int>
  public constructor() end constructor;

  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;

  destructor
    Cnt.D := Cnt.D + 1;
  end destructor;
end TSource;

public class Holder
  private owned _s: IEnumerable<int>? := null;

  public constructor() end constructor;

  public method Set(owned v: IEnumerable<int>)
    _s := v;
  end Set;

  public method SetThenThrow(owned v: IEnumerable<int>, k: int)
    _s := v;
    if k >= 0 then throw new InvalidOperationException("x"); end if;
  end SetThenThrow;

  public method SetOrThrow(owned v: IEnumerable<int>, k: int)
    if k >= 0 then throw new InvalidOperationException("x"); end if;
    _s := v;
  end SetOrThrow;

  public method N(): int
    return _s!.Count();
  end N;
end Holder;

public class Program
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end if;
    return i;
  end Boom;

  public static method Note() end Note;

  public static method Read(owned v: IEnumerable<int>): int
    return v.Count();
  end Read;

  public static method Read2(owned v: IEnumerable<int>, k: int): int
    return v.Count() + k;
  end Read2;

  public static method Make(): owned TSource
    return new TSource();
  end Make;

  public static method Disc(owned v: IEnumerable<int>): int
    var n := v.Count();
    _ := v;
    return n;
  end Disc;

  public static method Pass(owned v: IEnumerable<int>): owned IEnumerable<int>
    return v;
  end Pass;

  public static method Twice(owned v: IEnumerable<int>): IEnumerable<int>
    for var x in v do
      yield return x * 2;
    end for;
  end Twice;

  public static method GRead<T>(owned v: IEnumerable<T>): int
    return v.Count();
  end GRead;

  public static async method A(owned v: IEnumerable<int>): Task<int>
    return v.Count();
  end A;

  public static method Go(i: int): int
    var h := new Holder();
    try
      h.SetOrThrow(new TSource(), i);
    catch
      InvalidOperationException => Program.Note(),
    end try;
    return 1;
  end Go;

  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + Go(i);
    end for;
    Console.WriteLine(total.ToString());
    Console.WriteLine(Cnt.D.ToString());
  end Main;
end Program;
