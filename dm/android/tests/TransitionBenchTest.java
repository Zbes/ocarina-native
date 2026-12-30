package org.nxnative.android;

// JVM test with the Android API jar on the class path. No device or JNI.
public final class TransitionBenchTest {
    private static TransitionBench.Sample sample(String digest, long wait, long total) {
        return TransitionBench.Sample.parse("status=ok reason=validated setup_us=" + (total-wait)
            + " wait_us=" + wait + " total_us=" + total + " digest=" + digest
            + " bytes=1024 prepared=512 hit=1 lead_us=0");
    }
    public static void main(String[] args) {
        TransitionBench.Pairs p = new TransitionBench.Pairs();
        TransitionBench.Sample a = sample("aaaa", 4000, 9000), b = sample("AAAA", 1500, 10000);
        assert "ok".equals(p.add(a,b));
        assert "ok".equals(p.add(sample("d",8000,13000),sample("d",500,6000)));
        assert p.add(a,sample("bb",100,100)).contains("mismatch");
        assert "skip".equals(p.add(a,TransitionBench.Sample.parse("status=skip reason=missing")));
        assert p.count==2 && p.failed==1 && p.skipped==1;
        assert p.median(p.wait[0])==6.0 && p.median(p.wait[1])==1.0;
        assert p.median(p.total[0])==11.0 && p.median(p.total[1])==8.0;
        assert "fail".equals(TransitionBench.Sample.parse(null).status);
        assert "fail".equals(TransitionBench.Sample.parse(a.fields+" status=ok").status);
        assert "fail".equals(TransitionBench.Sample.parse(a.fields.replace("setup_us=5000","setup_us=5")).status);
        assert "fail".equals(sample("xyz",2,3).status);
        assert "fail".equals(sample("19",3,2).status);
        assert !TransitionBench.Sample.parse(a.fields+" path=/private").fields.contains("private");
        System.out.println("PASS: transition pairing, time accounting, invalid results and medians");
    }
}
