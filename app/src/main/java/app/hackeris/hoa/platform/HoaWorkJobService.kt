package app.hackeris.hoa.platform

import android.app.job.JobParameters
import android.app.job.JobService
import android.util.Log

/**
 * Android JobService executing scheduled @ohos:resourceschedule.workScheduler jobs.
 */
class HoaWorkJobService : JobService() {
    override fun onStartJob(params: JobParameters?): Boolean {
        val workId = params?.jobId ?: return false
        Log.i(TAG, "onStartJob workId=$workId")
        val workJson = HoaWorkSchedulerManager.markWorkStarted(applicationContext, workId)
        if (workJson != null) {
            HoaPlatformBridge.emit("resourceschedule.workScheduler", "workStart", workJson)
        }
        return false
    }

    override fun onStopJob(params: JobParameters?): Boolean {
        val workId = params?.jobId ?: return false
        Log.i(TAG, "onStopJob workId=$workId")
        val workJson = HoaWorkSchedulerManager.getWorkJson(applicationContext, workId)
        if (workJson != null) {
            HoaPlatformBridge.emit("resourceschedule.workScheduler", "workStop", workJson)
        }
        return false
    }

    companion object {
        private const val TAG = "HOA.WorkJobService"
    }
}
