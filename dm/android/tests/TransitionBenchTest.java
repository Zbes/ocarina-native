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
        assert p.waitWins==2 && p.totalWins==1 && p.waitTies==0 && p.totalTies==0;
        assert TransitionBench.Pairs.result(a,b).equals(" wait_faster=B total_faster=A");
        assert "ok".equals(p.add(a,a)) && p.waitTies==1 && p.totalTies==1;
        assert p.waitWins==2 && p.totalWins==1;
        assert TransitionBench.Pairs.result(a,a).equals(" wait_faster=tie total_faster=tie");
        assert "fail".equals(TransitionBench.Sample.parse(null).status);
        assert "fail".equals(TransitionBench.Sample.parse(a.fields+" status=ok").status);
        assert "fail".equals(TransitionBench.Sample.parse(a.fields.replace("setup_us=5000","setup_us=5")).status);
        assert "fail".equals(sample("xyz",2,3).status);
        assert "fail".equals(sample("19",3,2).status);
        assert !TransitionBench.Sample.parse(a.fields+" path=/private").fields.contains("private");
        String mixed = a.fields + " model_mib=2560 reuse=1 budget_kib=49152 array_us=5000 vertex_us=1000 image_us=4200";
        TransitionBench.Sample measured = TransitionBench.Sample.parse(mixed+" avail_mib=1",true);
        assert measured.status.equals("ok") && measured.fields.contains("budget_kib=49152");
        assert !measured.fields.contains("avail_mib"); // OS readings come from Java only
        assert TransitionBench.Sample.parse(mixed.replace("reuse=1","reuse=0"),true).status.equals("ok");
        assert TransitionBench.Sample.parse(mixed.replace("reuse=1","reuse=2"),true).status.equals("fail");
        assert TransitionBench.Sample.parse(mixed.replace("model_mib=2560","model_mib=4096"),true).status.equals("fail");
        assert TransitionBench.Sample.parse(mixed.replace(" image_us=4200",""),true).status.equals("fail");
        assert TransitionBench.Sample.parse(mixed.replace("array_us=5000","array_us=-9"),true).status.equals("fail");
        assert TransitionBench.Sample.parse("status=skip reason=vulkan_1_1",true).status.equals("skip");
        int[][] orders=new int[7][2];
        for (int which=0; which<5; ++which) for (int seq=0; seq<4; ++seq) {
            int group=TransitionBench.groupIndex(which,seq);
            if (which==4) assert group==(seq<2 ? 5 : 6);
            int first=TransitionBench.trialIndex(which,seq,0);
            assert first!=TransitionBench.trialIndex(which,seq,1);
            orders[group][first]++;
        }
        for (int[] group : orders) assert group[0]>0 && group[0]==group[1];
        System.out.println("PASS: mixed pressure groups, mandatory fields, balanced order, ties and split winners");
        System.out.println("PASS: transition pairing, time accounting, invalid results and medians");
    }
}
